// SPDX-License-Identifier: Apache-2.0
// What the compiler needs on netstandard2.1 for init-only properties (records).
#if !NET5_0_OR_GREATER
namespace System.Runtime.CompilerServices
{
    internal static class IsExternalInit { }
}
#endif
