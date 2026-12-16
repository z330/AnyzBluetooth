#ifndef ANYZBT_H
#define ANYZBT_H
#define ANYZBT_VERSION "1.1.0"
#define ANYZBT_DIR "/data/anyzbt"
#define ANYZBT_ALLOW ANYZBT_DIR "/allow.txt"   /* One vvvv:pppp per line, at most three. */
#define ANYZBT_STATUS ANYZBT_DIR "/status.txt" /* Rewritten every second while running. */
#define ANYZBT_LOG ANYZBT_DIR "/log.txt"
#define ANYZBT_STOP ANYZBT_DIR "/stop"     /* Create it to stop the payload. */
#define ANYZBT_RELOAD ANYZBT_DIR "/reload" /* Create it to read allow.txt again. */
#define ANYZBT_RECORD ANYZBT_DIR "/record" /* While it exists, raw reports are added to recording.txt. */
#define ANYZBT_RECORDING ANYZBT_DIR "/recording.txt"
#define ANYZBT_DEFAULT_ID 0x045e02fdu
#endif
