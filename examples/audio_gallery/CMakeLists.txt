# Audio gallery (#50): synthesizer sounds → <build>/gallery/audio/*.wav (+ .png spectrograms).
# Headless: always built, even without modules.
mge_add_game(audio_gallery
    SOURCES AudioGallery.cpp
    LIBRARIES mge_synth mge_procgen
    HEADLESS
    SMOKE_FRAMES 1)
if(EMSCRIPTEN)
    mge_wasm_node_files(audio_gallery)
endif()
