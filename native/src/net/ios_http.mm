// SPDX-License-Identifier: Apache-2.0
//
// See ios_http.hpp. Compiled with ARC, for iOS alone.
#include "net/ios_http.hpp"

#import <Foundation/Foundation.h>
#import <objc/runtime.h>

#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <optional>

#include "engines/errors.hpp"

#if !__has_feature(objc_arc)
#error "ios_http.mm is compiled with ARC (-fobjc-arc)"
#endif

namespace depz::net::ios {

namespace {

using depz::engines::EngineError;

std::string text(NSString *s) {
  const char *utf8 = s != nil ? s.UTF8String : nullptr;
  return utf8 != nullptr ? utf8 : "";
}

NSString *ns(const std::string &s) { return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding]; }

// One exchange: the session's queue fills it, the caller's thread takes from it (the sink and the progress
// are called on the thread that asked). It outlives every call of the delegate: run() waits for the session's last.
struct Exchange {
  std::mutex mu;
  std::condition_variable cv;
  std::deque<NSData *> data;
  size_t waiting = 0;  // bytes in data
  bool follow = true;  // a redirect: to https:// only, at most winhttp::kMaxRedirects
  int hops = 0;
  bool redirect_refused = false, done = false, stop = false, invalid = false;
  std::optional<int> status;
  std::string content_range, content_length;
  NSError *error = nil;
};

constexpr size_t kMostWaiting = 8u << 20;

ptrdiff_t g_exchange_offset = 0;

Exchange &exchange_of(id self) {
  return **reinterpret_cast<Exchange **>(static_cast<char *>((__bridge void *)self) + g_exchange_offset);
}

void will_redirect(id self, SEL, NSURLSession *, NSURLSessionTask *task, NSHTTPURLResponse *, NSURLRequest *next,
                   void (^answer)(NSURLRequest *)) {
  Exchange &x = exchange_of(self);
  std::lock_guard<std::mutex> lock(x.mu);
  if (!x.follow) return answer(nil);  // the redirect's own answer
  if (![next.URL.scheme.lowercaseString isEqualToString:@"https"] || ++x.hops > winhttp::kMaxRedirects) {
    x.redirect_refused = true;
    return answer(nil);
  }
  NSMutableURLRequest *r = [next mutableCopy];
  [task.originalRequest.allHTTPHeaderFields enumerateKeysAndObjectsUsingBlock:^(NSString *k, NSString *v, BOOL *) {
    if ([r valueForHTTPHeaderField:k] == nil && [k caseInsensitiveCompare:@"Authorization"] != NSOrderedSame)
      [r setValue:v forHTTPHeaderField:k];  // a resume's Range too
  }];
  answer(r);
}

void did_respond(id self, SEL, NSURLSession *, NSURLSessionDataTask *, NSURLResponse *response,
                 void (^answer)(NSURLSessionResponseDisposition)) {
  Exchange &x = exchange_of(self);
  {
    std::lock_guard<std::mutex> lock(x.mu);
    if ([response isKindOfClass:NSHTTPURLResponse.class]) {
      NSHTTPURLResponse *h = static_cast<NSHTTPURLResponse *>(response);
      x.content_range = text([h valueForHTTPHeaderField:@"Content-Range"]);
      x.content_length = text([h valueForHTTPHeaderField:@"Content-Length"]);
      x.status = static_cast<int>(h.statusCode);
    }
    x.cv.notify_all();
  }
  answer(NSURLSessionResponseAllow);
}

void did_receive(id self, SEL, NSURLSession *, NSURLSessionDataTask *, NSData *data) {
  Exchange &x = exchange_of(self);
  std::unique_lock<std::mutex> lock(x.mu);
  x.cv.wait(lock, [&] { return x.waiting < kMostWaiting || x.stop; });  // a slow sink holds the transfer back
  if (x.stop) return;
  x.data.push_back(data);
  x.waiting += data.length;
  x.cv.notify_all();
}

void did_complete(id self, SEL, NSURLSession *, NSURLSessionTask *, NSError *error) {
  Exchange &x = exchange_of(self);
  std::lock_guard<std::mutex> lock(x.mu);
  x.error = error;
  x.done = true;
  x.cv.notify_all();
}

void did_invalidate(id self, SEL, NSURLSession *, NSError *) {
  Exchange &x = exchange_of(self);
  std::lock_guard<std::mutex> lock(x.mu);
  x.invalid = true;
  x.cv.notify_all();
}

// Made at run time under a name of this image's own: libdepz and libdepz_inference both hold this code, and the
// Objective-C runtime keeps one class of a name (as avf_stream.mm's receiver).
Class delegate_class() {
  static Class cls = [] {
    char name[64];
    std::snprintf(name, sizeof name, "DepzHttpDelegate_%p", static_cast<const void *>(&g_exchange_offset));
    Class c = objc_allocateClassPair([NSObject class], name, 0);
    class_addIvar(c, "_exchange", sizeof(Exchange *), 3, @encode(void *));
    const auto add = [&](Protocol *p, SEL sel, IMP imp) {
      class_addProtocol(c, p);
      class_addMethod(c, sel, imp, protocol_getMethodDescription(p, sel, NO, YES).types);
    };
    add(@protocol(NSURLSessionDelegate), @selector(URLSession:didBecomeInvalidWithError:),
        reinterpret_cast<IMP>(did_invalidate));
    add(@protocol(NSURLSessionTaskDelegate),
        @selector(URLSession:task:willPerformHTTPRedirection:newRequest:completionHandler:),
        reinterpret_cast<IMP>(will_redirect));
    add(@protocol(NSURLSessionTaskDelegate), @selector(URLSession:task:didCompleteWithError:),
        reinterpret_cast<IMP>(did_complete));
    add(@protocol(NSURLSessionDataDelegate), @selector(URLSession:dataTask:didReceiveResponse:completionHandler:),
        reinterpret_cast<IMP>(did_respond));
    add(@protocol(NSURLSessionDataDelegate), @selector(URLSession:dataTask:didReceiveData:),
        reinterpret_cast<IMP>(did_receive));
    objc_registerClassPair(c);
    g_exchange_offset = ivar_getOffset(class_getInstanceVariable(c, "_exchange"));
    return c;
  }();
  return cls;
}

// The exchange from its start to its last call. on_data: each piece, on this thread; false stops it.
void run(Exchange &x, NSURLRequest *request, double idle_s, double whole_s,
         const std::function<bool(NSData *)> &on_data) {
  NSURLSessionConfiguration *conf = NSURLSessionConfiguration.ephemeralSessionConfiguration;
  conf.timeoutIntervalForRequest = idle_s;
  if (whole_s > 0) conf.timeoutIntervalForResource = whole_s;
  conf.requestCachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
  conf.URLCache = nil;
  conf.HTTPShouldSetCookies = NO;
  conf.HTTPCookieAcceptPolicy = NSHTTPCookieAcceptPolicyNever;
  id delegate = [[delegate_class() alloc] init];
  *reinterpret_cast<Exchange **>(static_cast<char *>((__bridge void *)delegate) + g_exchange_offset) = &x;
  NSURLSession *session = [NSURLSession sessionWithConfiguration:conf delegate:delegate delegateQueue:nil];
  const auto end = [&] {
    std::unique_lock<std::mutex> lock(x.mu);
    x.stop = true;
    x.cv.notify_all();
    lock.unlock();
    [session invalidateAndCancel];
    lock.lock();
    x.cv.wait(lock, [&] { return x.invalid; });
  };
  try {
    [[session dataTaskWithRequest:request] resume];
    for (;;) {
      NSData *piece = nil;
      {
        std::unique_lock<std::mutex> lock(x.mu);
        x.cv.wait(lock, [&] { return !x.data.empty() || x.done; });
        if (x.data.empty()) break;
        piece = x.data.front();
        x.data.pop_front();
        x.waiting -= piece.length;
        x.cv.notify_all();
      }
      if (!on_data(piece)) break;
    }
  } catch (...) {
    end();
    throw;
  }
  end();
}

bool no_server(NSError *e) {
  if (![e.domain isEqualToString:NSURLErrorDomain]) return false;
  switch (e.code) {
    case NSURLErrorCannotFindHost:
    case NSURLErrorCannotConnectToHost:
    case NSURLErrorDNSLookupFailed:
    case NSURLErrorNotConnectedToInternet:
    case NSURLErrorInternationalRoamingOff:
    case NSURLErrorDataNotAllowed:
    case NSURLErrorTimedOut:
      return true;
    default:
      return false;
  }
}

}  // namespace

void fetch(const FetchRequest &req) {
  @autoreleasepool {
    NSURL *url = [NSURL URLWithString:ns(req.url)];
    if (url == nil) throw EngineError(DEPZ_E_INVALID_ARGUMENT, "not a valid URL", {{"url", req.url}});
    NSMutableURLRequest *r = [NSMutableURLRequest requestWithURL:url];
    [r setValue:@"depz-engines/1" forHTTPHeaderField:@"User-Agent"];
    [r setValue:@"identity" forHTTPHeaderField:@"Accept-Encoding"];  // the file's own bytes and sizes
    if (req.offset > 0) [r setValue:ns("bytes=" + std::to_string(req.offset) + "-") forHTTPHeaderField:@"Range"];
    Exchange x;
    uint64_t done = req.offset, total = 0;
    bool stopped = false;
    run(x, r, 60, 0, [&](NSData *piece) {  // no byte for 60 s: given up (resumable)
      int status = 0;
      {
        std::lock_guard<std::mutex> lock(x.mu);
        status = x.status.value_or(0);
        total = winhttp::total_of(x.content_range, x.content_length, req.offset);
      }
      if (winhttp::answer_of(status, req.offset) != winhttp::Answer::bytes) return false;  // an error's page
      __block bool go = true;
      [piece enumerateByteRangesUsingBlock:^(const void *p, NSRange range, BOOL *stop) {
        go = req.sink(p, range.length);
        if (!go) *stop = YES;
      }];
      if (go) {
        done += piece.length;
        go = !req.progress || req.progress(done, total);
      }
      stopped = !go;
      return go;
    });
    const int status = x.status.value_or(0);
    if (stopped) throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"url", req.url}});
    const auto failed = [&](const std::string &why, const std::string &error) {
      throw EngineError(DEPZ_E_DOWNLOAD_FAILED, why, {{"url", req.url}, {"http_status", status}, {"error", error}});
    };
    if (status != 0) {
      const winhttp::Answer a = winhttp::answer_of(status, req.offset);
      if (a == winhttp::Answer::no_resume)
        throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the server does not resume downloads",
                          {{"url", req.url}, {"http_status", status}});
      if (x.redirect_refused) failed("the download failed", "a redirect that is not followed (https only, at most 10)");
      if (a != winhttp::Answer::bytes) failed("the download failed", "HTTP " + std::to_string(status));
    }
    if (x.error != nil) {
      const bool none = status == 0 && no_server(x.error);
      const bool no_name = none && [x.error.domain isEqualToString:NSURLErrorDomain] &&
                           (x.error.code == NSURLErrorCannotFindHost || x.error.code == NSURLErrorDNSLookupFailed);
      failed(no_name ? no_address_text(req.url) : none ? no_connection_text(req.url) : "the download failed",
             text(x.error.localizedDescription));
    }
    if (total > 0 && done != total) failed("the download failed", "the connection closed early");
  }
}

Response request(const Request &req) {
  @autoreleasepool {
    NSURL *url = [NSURL URLWithString:ns(req.url)];
    if (url == nil) throw std::invalid_argument("not a valid URL: " + req.url);
    NSMutableURLRequest *r = [NSMutableURLRequest requestWithURL:url];
    r.HTTPMethod = ns(req.method);
    for (const auto &[name, value] : req.headers) [r setValue:ns(value) forHTTPHeaderField:ns(name)];
    if (req.has_body) r.HTTPBody = [NSData dataWithBytes:req.body.data() length:req.body.size()];
    Exchange x;
    x.follow = req.method == "GET";
    Response out;
    const double s = req.timeout_s > 0.001 ? req.timeout_s : 0.001;
    run(x, r, s, s, [&](NSData *piece) {
      out.body.append(static_cast<const char *>(piece.bytes), piece.length);
      return true;
    });
    if (x.redirect_refused) throw RequestFailed("a redirect that is not followed (https only, at most 10)");
    if (x.error != nil)
      throw RequestFailed(text(x.error.localizedDescription),
                          [x.error.domain isEqualToString:NSURLErrorDomain] && x.error.code == NSURLErrorTimedOut);
    out.status = x.status.value_or(0);
    return out;
  }
}

}  // namespace depz::net::ios
