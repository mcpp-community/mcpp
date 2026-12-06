#!/usr/bin/env bash
# No path is resolved to its canonical form outside mcpp.libs.path_identity (SPEC-020).
#
# A path the user, the environment or the system gives is an address, opened and handed to a
# program as it is spelled; whether two paths name one object is answered by the path package
# (`same`, `within`, `beneath`, `object`), and a path whose links are to be followed is its
# `resolved` form. The physical spelling serves none of these uses: a call of `canonical(` or
# `weakly_canonical(` on std::filesystem or on mcpplibs.os's fs anywhere else is an error.
set -u
cd "$(dirname "$0")/../.."

found=$(grep -rnE '(filesystem|fs)::(weakly_)?canonical\(' src modules \
            --include='*.cpp' --include='*.cppm' 2>/dev/null \
        | grep -v '^modules/libs/src/path_identity.cppm:' | grep -v '/tests/')

if [ -n "$found" ]; then
    echo "::error::a path is resolved to its canonical form outside mcpp.libs.path_identity:"
    echo "$found"
    echo "an address is given(p); an object is same/within/beneath/object; links are followed by resolved(p)"
    exit 1
fi
echo "OK: no path is resolved to its canonical form outside mcpp.libs.path_identity"
