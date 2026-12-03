// F-023 witness driver: the "linger" case of tests/test_stop.cc (a confirmation lost on the way, A stopped, B's message
// delivered), run again and again until `stop()` returns false. The test file is included, not copied, so that the case is
// the committed one; main() of the test is renamed.
#define main test_stop_all_cases
#include "../../../tests/test_stop.cc"
#undef main

int main(int argc, char** argv)
{
    const int n = argc > 1 ? atoi(argv[1]) : 100;
    for (int i = 0; i < n; i++) {
        linger_for_the_last_confirmation();
        if (CHECK_RESULT() != 0) {
            fprintf(stderr, "stop() returned false after %d clean runs\n", i);
            return 1;
        }
    }
    return 0;
}
