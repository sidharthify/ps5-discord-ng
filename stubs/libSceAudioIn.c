/* Link stub for libSceAudioIn.sprx, which the SDK doesn't have. */
#define STUB(name) __asm__(".global " #name "\n.type " #name " @function\n" #name ":\n");

STUB(sceAudioInOpen)
STUB(sceAudioInInput)
STUB(sceAudioInClose)
