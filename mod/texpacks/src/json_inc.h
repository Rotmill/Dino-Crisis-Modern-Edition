// 07.12.2026 (S109): nlohmann/json for the core without the glTF writer (gltf.h includes it) - the texture pack import
// (texpacks.h) needs only the JSON
#pragma once
#if defined(__clang__)   // the game's clang (llvm-mingw 23): json.hpp 3.6.1 declares its literals as operator "" _json - deprecated
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunknown-warning-option"
#pragma clang diagnostic ignored "-Wdeprecated-literal-operator"
#endif
#include "../deps/json/json.hpp"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace dc {

using json = nlohmann::json;

}  // namespace dc
