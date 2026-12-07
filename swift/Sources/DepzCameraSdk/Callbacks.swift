// SPDX-License-Identifier: Apache-2.0
// What every extension's C callback does with a failure (c_api.md section 12: depz_error_set).

import CDepz

/// A callback's failure: depz_error_set's code, message and details; the status it returns.
func reportFailure(_ error: any Error) -> depz_status {
    let code: ErrorCode
    let message: String
    var details: String?
    if let e = error as? DepzError {
        code = e.code
        message = e.message
        if !e.details.isEmpty { details = e.detailsJSON }
    } else {
        code = .internal
        message = String(describing: error)
        details = JSONValue.object(["exception_type": .string(String(describing: type(of: error)))]).description
    }
    let clean = String(message.unicodeScalars.filter { $0 != "\0" })
    clean.withCString { m in
        if let details {
            details.withCString { depz_error_set(code.rawValue, m, $0) }
        } else {
            depz_error_set(code.rawValue, m, nil)
        }
    }
    return code.rawValue
}

/// Runs a callback's body: DEPZ_OK, or its failure as a status.
func callbackStatus(_ body: () throws -> Void) -> depz_status {
    do {
        try body()
        return depzOK
    } catch {
        return reportFailure(error)
    }
}
