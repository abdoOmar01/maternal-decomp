# which C lines do the random events not reach: cover.sh SECONDS SEED [keep] [story|battles]
# keep = add to the last run
T=story; F=.; K=
for a in "$3" "$4"; do case "$a" in keep) K=1;; battles) T=battles;; story) T=story;; esac; done
[ $T = battles ] && F="battle|rewards" || F="bag|script|goods|comm|scenes|enc"
mkdir -p build/checks
[ $K ] || rm -rf build/cov/runs
cmake -S . -B build/cov -G Ninja -DTEST_COVERAGE=ON >/dev/null; cmake --build build/cov 2>&1 | grep -E "error|warning: unused"
EXE=build/cov/maternal.exe bash tools/checks/$T.sh $1 $2 > build/checks/cover.txt
grep -E "compared, | events$|MISMATCH|rc|f_19_A" build/checks/cover.txt
python tools/tested.py --list > build/checks/cover_lines.txt; tail -1 build/checks/cover_lines.txt
grep "never executed" build/checks/cover_lines.txt | grep -E "$F"
