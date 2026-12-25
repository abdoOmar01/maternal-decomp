# repeat the first random event with a mismatch in function FUNC: repeat.sh FUNC [n]
mkdir -p build/checks
f=$(grep -l "MISMATCH f_.._$1" build/checks/st_*.txt | sed -n ${2:-1}p); L=$(grep -h "MISMATCH f_.._$1" $f | head -1 | sed 's/.*changed: //'); echo $f
CH=${L%% buttons*}; S=${L##*buttons }
build/cmake/maternal.exe --headless --verify --replay tests/replays/teleport.txt --sram ${f%.txt}.srm --fuzz-events 680 1 $S --fuzz-only $1 --fuzz-set "$CH" -v 2>&1 | grep -E "fatal|MISM|events$|NOTE" | sed 's/ | changed.*//' | cut -c1-${W:-1800}
