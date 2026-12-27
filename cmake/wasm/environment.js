// Environment variables of a WebAssembly build (cmake/MgeWasm.cmake). Emscripten starts with its own instead of
// those of the computer. In Node.js, take the ones of the process, for MGE_MAX_FRAMES and the like. A page can give
// some with `Module = {mgeEnvironment: {MGE_MAX_FRAMES: "600"}}`.
(Module["preRun"] ||= []).push(() => {
  if (typeof ENV === "undefined") return; // Nothing in the program reads any
  if (typeof process === "object" && process.versions?.node) Object.assign(ENV, process.env);
  Object.assign(ENV, Module["mgeEnvironment"]);
});
