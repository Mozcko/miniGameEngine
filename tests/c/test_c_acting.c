#if defined(_WIN32)
#include <stdlib.h>
#define SET_ENV(name, value) _putenv_s(name, value)
#else
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* setenv */
#endif
#include <stdlib.h>
#define SET_ENV(name, value) setenv(name, value, 1)
#endif

#include "test_c.h"

/* Overlays, gestures, faces and mouths (#541-#550) in a headless app */

/* A head with some of the morph targets of ARKit (also bindings/testdata/face.gltf) */
static const char kFaceGltf[] =
    "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":72,\"uri\":\"data:application/octet-str"
    "eam;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAA\"}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffs"
    "et\":36,\"byteLength\":36}],\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"ty"
    "pe\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},{\"bufferView\":1,\"componentType\":5126,\"count\":3,\""
    "type\":\"VEC3\",\"min\":[0,0,0],\"max\":[0,0,0]}],\"meshes\":[{\"name\":\"Head\",\"extras\":{\"targetNam"
    "es\":[\"jawOpen\",\"mouthFunnel\",\"browInnerUp\",\"browDownLeft\",\"eyeBlinkLeft\",\"eyeBlinkRight\""
    ",\"mouthFrownLeft\"]},\"primitives\":[{\"attributes\":{\"POSITION\":0},\"targets\":[{\"POSITION\":1}"
    ",{\"POSITION\":1},{\"POSITION\":1},{\"POSITION\":1},{\"POSITION\":1},{\"POSITION\":1},{\"POSITION\":"
    "1}]}]}],\"nodes\":[{\"name\":\"Head\",\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";

/* A head with a tail of three joints behind it (also bindings/testdata/tail.gltf) */
static const char kTailGltf[] =
    "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":224,\"uri\":\"data:application/octet-stre"
    "am;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAA"
    "AAAIA/AAAAAAAAAADzBDU/8wQ1PwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAA"
    "AAAAAAAAAIA/AAAAAAAAAAAAAAAAAAAAAAAAgD8=\"}],\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byt"
    "eLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":24},{\"buffer\":0,\"byteOffset\":60,\"byt"
    "eLength\":48},{\"buffer\":0,\"byteOffset\":108,\"byteLength\":8},{\"buffer\":0,\"byteOffset\":116,\"by"
    "teLength\":32},{\"buffer\":0,\"byteOffset\":160,\"byteLength\":64}],\"accessors\":[{\"bufferView\":0,"
    "\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},{\"bufferView\":1,"
    "\"componentType\":5123,\"count\":3,\"type\":\"VEC4\"},{\"bufferView\":2,\"componentType\":5126,\"count\""
    ":3,\"type\":\"VEC4\"}],\"meshes\":[{\"name\":\"Tri\",\"primitives\":[{\"attributes\":{\"POSITION\":0,"
    "\"JOIN"
    "TS_0\":1,\"WEIGHTS_0\":2}}]}],\"nodes\":[{\"name\":\"Body\",\"mesh\":0,\"skin\":0},{\"name\":\"Head\","
    "\"tran"
    "slation\":[0,1,0],\"children\":[2]},{\"name\":\"Tail_1\",\"translation\":[0,0,-0.1],\"children\":[3]}"
    ",{\"name\":\"Tail_2\",\"translation\":[0,-0.2,0],\"children\":[4]},{\"name\":\"Tail_3\",\"translation\":"
    "[0,-0.2,0]}],\"skins\":[{\"joints\":[1,2,3,4]}],\"scenes\":[{\"nodes\":[0,1]}],\"scene\":0}";

static const char kGestures[] = "{\"format\":\"mge-gestures\",\"gestures\":{"
                                "\"wave\":{\"clip\":\"Spin\",\"blend\":\"additive\"},"
                                "\"bow\":{\"turns\":{\"Bone\":[[0,[0,0,0]],[0.1,[30,0,0]],[0.2,[0,0,0]]]}},"
                                "\"fly\":{\"clip\":\"Fly\"}}}";
static const char kFace[] =
    "{\"format\":\"mge-face\",\"emotions\":{\"proud\":{\"turns\":{\"Bone\":[-10,0,0]}}},"
    "\"jaw\":{\"joint\":\"Bone\",\"degrees\":18}}";

typedef struct Acting {
    mge_model* body;
    mge_model* head;
    mge_model* tail;
    mge_viseme_track* track;
    mge_entity ana;
    mge_entity bea;
    mge_entity cat;
    int frame;
    int failures;
} Acting;

#define ACT_CHECK(state, cond)                                                                               \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            fprintf(stderr, "FAIL at %s:%d: %s\n", __FILE__, __LINE__, #cond);                               \
            (state)->failures++;                                                                             \
        }                                                                                                    \
    } while (0)

static void bad_calls(mge_app* app, Acting* s) {
    const mge_entity gone = MGE_NULL_ENTITY;
    const float nan = nanf("");
    const float turn[3] = {10.0f, 0.0f, 0.0f};
    ACT_CHECK(s, mge_overlay_play(app, gone, "Spin", 0, true, 1, NULL, MGE_BLEND_REPLACE) ==
                     MGE_ERROR_INVALID_HANDLE);
    ACT_CHECK(s, mge_overlay_play(app, s->ana, "Jump", 0, true, 1, NULL, MGE_BLEND_REPLACE) ==
                     MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_overlay_play(app, s->ana, "Spin", 0, true, 1, NULL, (mge_layer_blend)3) ==
                     MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_overlay_play(app, s->ana, NULL, 0, true, 1, NULL, MGE_BLEND_REPLACE) ==
                     MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_overlay_set_morph(app, s->ana, "jawOpen", nan, 1) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_overlay_turn_joint(app, s->ana, "Bone", NULL) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_overlay_turn_joint(app, gone, "Bone", turn) == MGE_ERROR_INVALID_HANDLE);

    ACT_CHECK(s, mge_gesture_play(app, s->ana, "nod", 1, 0) == MGE_ERROR_NOT_FOUND); /* It knows none yet */
    ACT_CHECK(s, mge_gestures_parse(app, s->ana, "{}") == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, strstr(mge_last_error(), "mge-gestures") != NULL);
    ACT_CHECK(s, mge_gestures_load(app, s->ana, "no/such.gestures.json") == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_gestures_basic(app, gone, "Bone", NULL, NULL) == MGE_ERROR_INVALID_HANDLE);

    ACT_CHECK(s, mge_face_from_model(app, s->ana) == MGE_ERROR_NOT_FOUND); /* Without morph targets */
    ACT_CHECK(s, mge_face_from_model(app, gone) == MGE_ERROR_INVALID_HANDLE);
    ACT_CHECK(s, mge_face_parse(app, s->ana, "{\"format\":\"mge-face\",\"nose\":1}") ==
                     MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, strstr(mge_last_error(), "/nose") != NULL);
    ACT_CHECK(s, mge_face_load(app, s->ana, "no/such.face.json") == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_face_emotion(app, s->ana, "proud") == 0.0f && mge_face_lids(app, s->ana) == 0.0f);

    ACT_CHECK(s, mge_viseme_track_parse("nothing of the kind") == NULL);
    ACT_CHECK(s, mge_viseme_track_load("no/such.visemes") == NULL);
    ACT_CHECK(s, mge_lip_sync_speak(app, s->ana, NULL, 0) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_lip_sync_speak(app, gone, s->track, 0) == MGE_ERROR_INVALID_HANDLE);

    ACT_CHECK(s, mge_attention_setup(app, gone, NULL) == MGE_ERROR_INVALID_HANDLE);
    ACT_CHECK(s, mge_attention_setup(app, s->ana, "Nose") == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_attention_look(app, s->ana, "it", gone, NULL, 0, 1) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_attention_look(app, s->ana, "it", s->ana, NULL, 0, 1) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_attention_look(app, s->ana, NULL, gone, turn, 0, 1) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_attention_look(app, s->ana, "it", gone, turn, nan, 1) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_attention_set_joint(app, s->ana, "Bone", 1, 9, 9) == MGE_ERROR_INVALID_HANDLE);
    mge_attention_settings settings;
    memset(&settings, 0, sizeof(settings));
    settings.struct_size = sizeof(settings);
    ACT_CHECK(s, mge_attention_get_settings(app, s->ana, &settings) == MGE_ERROR_INVALID_HANDLE);
    ACT_CHECK(s, mge_attention_target(app, s->ana) == NULL);
    ACT_CHECK(s, mge_attention_gaze(app, s->ana, NULL, NULL) == 0.0f);

    mge_spring_chain chain;
    mge_transform place;
    memset(&chain, 0, sizeof(chain));
    ACT_CHECK(s, mge_springs_add_chain(app, s->cat, "Tail_1", &chain) == MGE_ERROR_INVALID_ARGUMENT);
    mge_spring_chain_default(&chain);
    ACT_CHECK(s, chain.struct_size == sizeof(chain) && chain.stiffness > 0.0f && chain.max_degrees > 0.0f);
    ACT_CHECK(s, mge_springs_add_chain(app, s->cat, "Ear", &chain) == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_springs_add_chain(app, s->cat, NULL, &chain) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_springs_add_chain(app, gone, "Tail_1", NULL) == MGE_ERROR_INVALID_HANDLE);
    chain.damping = nan;
    ACT_CHECK(s, mge_springs_add_chain(app, s->cat, "Tail_1", &chain) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_springs_add_chains(app, s->cat, "tail", &chain) == 0);
    ACT_CHECK(s, mge_springs_add_chains(app, gone, "tail", NULL) == 0);
    ACT_CHECK(s, mge_springs_set(app, s->cat, NULL, 1.0f) == MGE_ERROR_INVALID_HANDLE); /* None yet */
    ACT_CHECK(s, mge_springs_add_collider(app, s->cat, "Ear", turn, NULL, 1) == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_springs_add_collider(app, s->cat, NULL, NULL, NULL, 1) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_springs_add_collider(app, s->cat, NULL, turn, NULL, -1) == MGE_ERROR_INVALID_ARGUMENT);
    ACT_CHECK(s, mge_springs_add_bone_collider(app, s->cat, "Head", "Ear", 1) == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, !mge_model_joint(app, s->cat, "Ear", &place) && !mge_model_joint(app, gone, "Head", &place));

    /* Nobody there: nothing happens */
    mge_springs_reset(app, gone);
    mge_springs_clear(app, gone);
    mge_attention_forget(app, gone, NULL);
    mge_overlay_clear(app, gone);
    mge_gesture_stop(app, gone, NULL);
    mge_face_blink(app, gone);
    mge_face_look(app, gone, 0, 0);
    mge_face_set_idle(app, gone, 0, 0, 0, 0);
    mge_lip_sync_follow(app, gone, 0);
    mge_lip_sync_set_level(app, gone, 1);
    mge_lip_sync_stop(app, gone);
    ACT_CHECK(s, !mge_gesture_playing(app, gone, NULL) && !mge_lip_sync_speaking(app, gone));
}

/* She looks at him, and he at a noise that is more important */
static void set_attention(mge_app* app, Acting* s) {
    const float noise[3] = {-3.0f, 0.5f, 3.0f};
    mge_attention_settings settings;
    ACT_CHECK(s, mge_attention_setup(app, s->ana, "Bone") == MGE_OK);
    ACT_CHECK(s, mge_attention_setup(app, s->bea, NULL) == MGE_OK); /* Only a face */
    ACT_CHECK(s, mge_attention_set_joint(app, s->ana, "Bone", 1.0f, 40.0f, 20.0f) == MGE_OK);
    ACT_CHECK(s, mge_attention_set_joint(app, s->ana, "Body", 1.0f, 40.0f, 20.0f) == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_attention_set_joint(app, s->ana, "Bone", -1.0f, 40.0f, 20.0f) ==
                     MGE_ERROR_INVALID_ARGUMENT);
    memset(&settings, 0, sizeof(settings));
    ACT_CHECK(s, mge_attention_get_settings(app, s->bea, &settings) == MGE_ERROR_INVALID_ARGUMENT);
    settings.struct_size = sizeof(settings);
    ACT_CHECK(s, mge_attention_get_settings(app, s->bea, &settings) == MGE_OK);
    ACT_CHECK(s, settings.strength == 1.0f && settings.reach[0] > 90.0f);
    settings.eyes[1] = 0.5f;
    settings.eyes_seconds = 0.1f;
    ACT_CHECK(s, mge_attention_set_settings(app, s->bea, &settings) == MGE_OK);
    settings.reach[0] = -1.0f;
    ACT_CHECK(s, mge_attention_set_settings(app, s->bea, &settings) == MGE_ERROR_INVALID_ARGUMENT);
    settings.reach[0] = nanf("");
    ACT_CHECK(s, mge_attention_set_settings(app, s->bea, &settings) == MGE_ERROR_INVALID_ARGUMENT);
    mge_transform place;
    ACT_CHECK(s, mge_transform_get(app, s->bea, &place) == MGE_OK);
    place.position[2] = 4.0f;
    ACT_CHECK(s, mge_transform_set(app, s->bea, &place) == MGE_OK);
    ACT_CHECK(s, mge_attention_look(app, s->ana, "bea", s->bea, NULL, 1.0f, 1.0f) == MGE_OK);
    ACT_CHECK(s, mge_attention_look(app, s->ana, "noise", MGE_NULL_ENTITY, noise, 2.0f, 1.0f) == MGE_OK);
    ACT_CHECK(s, mge_attention_look(app, s->bea, "ana", s->ana, noise, 1.0f, 1.0f) == MGE_OK);
}

/* A tail that hangs, and a body that it goes around */
static void set_springs(mge_app* app, Acting* s) {
    const float below[3] = {0.0f, -0.5f, 0.0f};
    mge_spring_chain chain;
    mge_spring_chain_default(&chain);
    ACT_CHECK(s, mge_springs_add_chains(app, s->cat, "TAIL", NULL) == 1);
    chain.stiffness = 1.5f;
    ACT_CHECK(s, mge_springs_add_chain(app, s->cat, "Tail_1", &chain) == MGE_OK); /* The same one */
    ACT_CHECK(s, mge_springs_add_collider(app, s->cat, "Head", below, below, 0.05f) == MGE_OK);
    ACT_CHECK(s, mge_springs_add_bone_collider(app, s->cat, "Head", "Tail_1", 0.01f) == MGE_OK);
    ACT_CHECK(s, mge_springs_set(app, s->cat, NULL, 1.0f) == MGE_OK);
}

/* How far behind the end of the tail is */
static float tail_behind(mge_app* app, Acting* s) {
    mge_transform head;
    mge_transform end;
    ACT_CHECK(s, mge_model_joint(app, s->cat, "Head", &head) && mge_model_joint(app, s->cat, "Tail_3", &end));
    ACT_CHECK(s, fabsf(head.position[1] - 1.0f) < 1e-3f);
    return head.position[0] - end.position[0];
}
static void move_cat(mge_app* app, Acting* s) {
    const float wind[3] = {-9.0f, 0.0f, 0.0f};
    mge_transform place;
    if (s->frame >= 10 && s->frame < 30) { /* 3 m/s, all of a sudden */
        ACT_CHECK(s, mge_transform_get(app, s->cat, &place) == MGE_OK);
        place.position[0] += 0.05f;
        ACT_CHECK(s, mge_transform_set(app, s->cat, &place) == MGE_OK);
    }
    if (s->frame == 9) ACT_CHECK(s, fabsf(tail_behind(app, s)) < 1e-3f);
    if (s->frame == 15) ACT_CHECK(s, tail_behind(app, s) > 0.05f);
    if (s->frame == 40) ACT_CHECK(s, mge_springs_set(app, s->cat, wind, 1.0f) == MGE_OK);
    if (s->frame == 98) {
        ACT_CHECK(s, tail_behind(app, s) > 0.03f);
        mge_springs_clear(app, s->cat);
    }
    if (s->frame == 100) ACT_CHECK(s, fabsf(tail_behind(app, s)) < 1e-3f);
}

static bool acting_init(mge_app* app, void* user_data) {
    Acting* s = (Acting*)user_data;
    s->body = mge_model_load_memory(app, test_c_skinned_gltf(), strlen(test_c_skinned_gltf()));
    s->head = mge_model_load_memory(app, kFaceGltf, strlen(kFaceGltf));
    s->tail = mge_model_load_memory(app, kTailGltf, strlen(kTailGltf));
    if (!s->body || !s->head || !s->tail) return false;
    s->cat = mge_model_instantiate(app, s->tail);
    s->ana = mge_model_instantiate(app, s->body);
    s->bea = mge_model_instantiate(app, s->head);

    s->track = mge_viseme_track_from_text("Mama, papa.", 1.0f, "es");
    ACT_CHECK(s, fabsf(mge_viseme_track_duration(s->track) - 1.0f) < 1e-3f);
    ACT_CHECK(s, mge_viseme_track_key_count(s->track) > 6);
    float time = -1.0f;
    float weight = -1.0f;
    bool lipsMeet = false;
    for (int i = 0; i < mge_viseme_track_key_count(s->track); ++i)
        if (strcmp(mge_viseme_track_key(s->track, i, &time, &weight), "PP") == 0) lipsMeet = true;
    ACT_CHECK(s, lipsMeet && time > 0.5f && weight >= 0.0f);
    ACT_CHECK(s, mge_viseme_track_key(s->track, -1, NULL, NULL) == NULL);
    ACT_CHECK(s, mge_viseme_track_key(s->track, 0, NULL, NULL) != NULL);
    bad_calls(app, s);

    ACT_CHECK(s, mge_gestures_basic(app, s->ana, "Bone", NULL, NULL) == MGE_OK);
    ACT_CHECK(s, mge_gestures_parse(app, s->ana, kGestures) == MGE_OK); /* Together with the others */
    ACT_CHECK(s, mge_gesture_play(app, s->ana, "nod", 1.0f, 0.0f) == MGE_OK);
    ACT_CHECK(s, mge_gesture_play(app, s->ana, "wave", 1.0f, 0.0f) == MGE_OK); /* As long as the clip */
    ACT_CHECK(s, mge_gesture_play(app, s->ana, "bow", 1.0f, 0.0f) == MGE_OK);
    ACT_CHECK(s, mge_gesture_play(app, s->ana, "fly", 1.0f, 0.0f) == MGE_ERROR_NOT_FOUND); /* No clip */
    ACT_CHECK(s, mge_gesture_play(app, s->ana, "shrug", 1.0f, 0.0f) == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_face_parse(app, s->ana, kFace) == MGE_OK);
    ACT_CHECK(s, mge_face_feel(app, s->ana, "proud", 0.8f, 0.0f) == MGE_OK);

    set_attention(app, s);
    set_springs(app, s);
    ACT_CHECK(s, mge_face_from_model(app, s->bea) == MGE_OK);
    mge_face_set_idle(app, s->bea, 0.0f, 0.0f, 0.0f, 7);
    ACT_CHECK(s, mge_face_feel(app, s->bea, "angry", 0.6f, 0.2f) == MGE_OK);
    ACT_CHECK(s, mge_face_feel(app, s->bea, "proud", 0.6f, 0.2f) == MGE_ERROR_NOT_FOUND);
    ACT_CHECK(s, mge_lip_sync_speak(app, s->bea, s->track, 0.0f) == MGE_OK);
    mge_viseme_track_destroy(s->track); /* She goes on */
    s->track = NULL;
    return s->failures == 0;
}

static void acting_update(mge_app* app, float dt, void* user_data) {
    Acting* s = (Acting*)user_data;
    const float turn[3] = {10.0f, 0.0f, 0.0f};
    (void)dt;
    s->frame++;
    move_cat(app, s);
    mge_overlay_clear(app, s->ana);
    ACT_CHECK(s, mge_overlay_play(app, s->ana, "Idle", (float)s->frame / 60.0f, true, 0.5f, "Bone",
                                  MGE_BLEND_ADDITIVE_FROM_REST) == MGE_OK);
    ACT_CHECK(s, mge_overlay_turn_joint(app, s->ana, "Bone", turn) == MGE_OK);
    mge_overlay_clear(app, s->bea);
    ACT_CHECK(s, mge_overlay_set_morph(app, s->bea, "mouthFrownLeft", 0.5f, 1.0f) == MGE_OK);
    switch (s->frame) {
    case 6: /* Halfway to angry, talking and nodding */
        ACT_CHECK(s, mge_face_emotion(app, s->bea, "angry") > 0.05f);
        ACT_CHECK(s, mge_face_emotion(app, s->bea, "angry") < 0.55f);
        ACT_CHECK(s, mge_lip_sync_speaking(app, s->bea));
        ACT_CHECK(s, mge_gesture_playing(app, s->ana, "bow") && mge_gesture_playing(app, s->ana, "wave"));
        ACT_CHECK(s, fabsf(mge_face_emotion(app, s->ana, "proud") - 0.8f) < 1e-3f);
        break;
    case 29: {
        float head[2] = {0.0f, 0.0f};
        float eyes[2] = {0.0f, 0.0f};
        const char* target = mge_attention_target(app, s->ana);
        ACT_CHECK(s, target && strcmp(target, "noise") == 0);
        ACT_CHECK(s, mge_attention_gaze(app, s->ana, head, eyes) > 0.5f);
        ACT_CHECK(s, fabsf(eyes[0] + 45.0f) < 3.0f && fabsf(head[0] + 45.0f) < 3.0f); /* To its right */
        ACT_CHECK(s, mge_attention_target(app, s->bea) == NULL);                      /* It is behind her */
        mge_attention_forget(app, s->ana, "noise");
        break;
    }
    case 30:
        ACT_CHECK(s, fabsf(mge_face_emotion(app, s->bea, "angry") - 0.6f) < 1e-3f);
        ACT_CHECK(s, !mge_gesture_playing(app, s->ana, "bow") && mge_gesture_playing(app, s->ana, "nod"));
        ACT_CHECK(s, mge_face_lids(app, s->bea) == 0.0f); /* It doesn't blink by itself */
        mge_face_blink(app, s->bea);
        mge_face_look(app, s->bea, 10.0f, -5.0f);
        mge_gesture_stop(app, s->ana, NULL);
        ACT_CHECK(s, mge_face_feel(app, s->bea, NULL, 1.0f, 0.1f) == MGE_OK);
        break;
    case 35: ACT_CHECK(s, mge_face_lids(app, s->bea) > 0.3f); break;
    case 60:
        ACT_CHECK(s, strcmp(mge_attention_target(app, s->ana), "bea") == 0);
        ACT_CHECK(s, !mge_gesture_playing(app, s->ana, NULL));
        ACT_CHECK(s, mge_face_emotion(app, s->bea, "angry") < 1e-3f);
        ACT_CHECK(s, mge_face_lids(app, s->bea) == 0.0f);
        break;
    case 80: ACT_CHECK(s, !mge_lip_sync_speaking(app, s->bea)); break;
    default: break;
    }
    if (s->frame > 80) mge_lip_sync_set_level(app, s->bea, 0.9f);
    if (s->frame == 100) {
        ACT_CHECK(s, mge_lip_sync_viseme(app, s->bea, "aa") > 0.2f);
        ACT_CHECK(s, mge_lip_sync_viseme(app, s->bea, "zz") == 0.0f);
        mge_app_request_stop(app);
    }
}

int test_c_acting(void) {
    Acting state;
    memset(&state, 0, sizeof(state));
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.title = "Test acting";
    config.headless = true;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = acting_init;
    callbacks.on_update = acting_update;
    callbacks.user_data = &state;
    SET_ENV("MGE_DETERMINISTIC", "1"); /* Each frame is 1/60 s */
    const int code = mge_app_run(&config, &callbacks);
    SET_ENV("MGE_DETERMINISTIC", "0");
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.failures, 0);
    TEST_ASSERT_EQ(state.frame, 100);
    mge_model_destroy(state.body);
    mge_model_destroy(state.head);
    mge_model_destroy(state.tail);

    TEST_ASSERT_EQ(mge_gesture_play(NULL, 0, "nod", 1.0f, 0.0f), MGE_ERROR_INVALID_HANDLE);
    TEST_ASSERT_EQ(mge_viseme_track_key_count(NULL), 0);
    TEST_ASSERT(mge_viseme_track_duration(NULL) == 0.0f);
    mge_viseme_track_destroy(NULL);
    return 0;
}
