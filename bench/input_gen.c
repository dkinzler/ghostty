#include <ctype.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NUM_SAMPLES 1000

static void emit(int fd, int type, int code, int val)
{
    struct input_event ie;
    ie.type = type;
    ie.code = code;
    ie.value = val;
    /* timestamp values below are ignored */
    ie.time.tv_sec = 0;
    ie.time.tv_usec = 0;

    if (write(fd, &ie, sizeof(ie)) != sizeof(ie)) {
        perror("write");
        exit(EXIT_FAILURE);
    }
}

static int64_t timestamp_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static const int keys[26] = {
    KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G,
    KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M, KEY_N,
    KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U,
    KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
};

int main(void)
{
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        perror("/dev/uinput");
        return EXIT_FAILURE;
    }

    /* Tell uinput this device generates keyboard events. */
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0) {
        perror("UI_SET_EVBIT");
        return EXIT_FAILURE;
    }

    /* Enable A-Z. */
    for (int i = 0; i < 26; i++) {
        if (ioctl(fd, UI_SET_KEYBIT, keys[i]) < 0) {
            perror("UI_SET_KEYBIT");
            return EXIT_FAILURE;
        }
    }

    struct uinput_setup setup = {
        .id = {
            .bustype = BUS_USB,
            .vendor  = 0x1234,
            .product = 0x5678,
            .version = 1,
        },
    };
    strcpy(setup.name, "Totally Real Keyboard Device");

    if (ioctl(fd, UI_DEV_SETUP, &setup) < 0) {
        perror("UI_DEV_SETUP");
        return EXIT_FAILURE;
    }

    if (ioctl(fd, UI_DEV_CREATE) < 0) {
        perror("UI_DEV_CREATE");
        return EXIT_FAILURE;
    }

    /* Give the compositor time to notice the new device. */
    sleep(1);

    srand((unsigned)time(NULL));

    for (int i = 0; i < NUM_SAMPLES; i++) {
        int offset = rand() % 26;
        int key = keys[offset];

        /*
         * This is our input timestamp:
         * immediately before submitting the key-down event.
         */
        int64_t timestamp = timestamp_ns();

        emit(fd, EV_KEY, key, 1);
        emit(fd, EV_SYN, SYN_REPORT, 0);
        emit(fd, EV_KEY, key, 0);
        emit(fd, EV_SYN, SYN_REPORT, 0);
        
        char c = 'a' + offset;
        // Switch y and z because of German keyboard layout.
        if (c == 'z') {
            c = 'y';
        } else if (c == 'y') {
            c = 'z';
        }
        printf("%d %c %ld\n", i, c, timestamp);
        fflush(stdout);

        struct timespec delay = {
            .tv_sec = 0,
            // sleep random duration between 100-110ms
            .tv_nsec = (100 + (rand() % 10)) * 1000 * 1000,
        };
        nanosleep(&delay, NULL);
    }

    
    /*
     * Give userspace some time to read the events before we destroy the
     * device with UI_DEV_DESTOY.
     */
    sleep(1);

    if (ioctl(fd, UI_DEV_DESTROY) < 0)
        perror("UI_DEV_DESTROY");
    close(fd);

    return 0;
}
