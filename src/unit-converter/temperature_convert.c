#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>

enum { maxInputMilliDegrees = 100000000 };

static size_t read_frame(char *frame, size_t capacity)
{
    size_t size = 0;
    while (size < capacity) {
        ssize_t count = read(STDIN_FILENO, frame + size, capacity - size);
        if (count == 0)
            return size;
        if (count < 0) {
            if (errno == EINTR)
                continue;
            return 0;
        }
        size += (size_t)count;
    }
    return 0;
}

static bool parse_millidegrees(const char *number, const char *end, int *value)
{
    bool negative = *number == '-';
    if (negative)
        ++number;
    if (number == end || (*number == '0' && (negative || end - number != 1)))
        return false;

    int magnitude = 0;
    for (; number < end; ++number) {
        if (*number < '0' || *number > '9')
            return false;
        magnitude = magnitude * 10 + (*number - '0');
        if (magnitude > maxInputMilliDegrees)
            return false;
    }
    *value = negative ? -magnitude : magnitude;
    return true;
}

// Both divisors are odd, so an integer numerator can never be exactly halfway.
static int round_ratio(int numerator, int denominator)
{
    const int half = denominator / 2;
    return (numerator + (numerator < 0 ? -half : half)) / denominator;
}

int main(void)
{
    char frame[32];
    const size_t length = read_frame(frame, sizeof(frame));
    if (length < 4 || frame[length - 1] != '\n' || (frame[0] != 'C' && frame[0] != 'F') || frame[1] != ' ')
        return 2;
    int input;
    if (!parse_millidegrees(frame + 2, frame + length - 1, &input))
        return 2;

    int output = frame[0] == 'C' ? round_ratio(input * 9, 5) + 32000
                                 : round_ratio((input - 32000) * 5, 9);
    char reply[32];
    int size = snprintf(reply, sizeof(reply), "RESULT %d\n", output);
    ssize_t written;
    do {
        written = write(STDOUT_FILENO, reply, (size_t)size);
    } while (written < 0 && errno == EINTR);
    return written == size ? 0 : 1;
}
