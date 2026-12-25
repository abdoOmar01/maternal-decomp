# which C lines do the random events not reach: cover.sh SECONDS SEED [keep]
mkdir -p build/checks
[ "$3" = keep ] || find build/cov -name "*.gcda" -delete 2>/dev/null
cmake -S . -B build/cov -G Ninja -DTEST_COVERAGE=ON >/dev/null; cmake --build build/cov 2>&1 | grep -E "error|warning: unused"
EXE=build/cov/maternal.exe bash tools/checks/story.sh $1 $2 > build/checks/cover.txt
grep -E "compared, | events$|MISMATCH|rc|f_19_A" build/checks/cover.txt
python tools/tested.py --list > build/checks/cover_lines.txt; tail -1 build/checks/cover_lines.txt
grep "never executed" build/checks/cover_lines.txt | grep -E "bag|script|goods|comm|scenes|enc"
