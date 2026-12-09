// Console entry point for the test runner target.
namespace lik { int run_selftests(bool verbose); }

int main() {
    return lik::run_selftests(true);
}
