# The simulated tests of the clock switch: "make -j20 test" (about a minute; parts with an s: a mode that is scaled up to the panel). The driver itself is built by ../makefile.
# Every result file is written anew by its run, and a test that does not compile stops make before any run.
OUT = ../../build/clocktest
FLAGS = -g -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -Wno-unused-variable
CORE = nvmem_seq.h nvmem_fb.h nvstage_core.h nvclk_core.h nvmem_sim.h
SPEEDS = 1500 1795 2300
RUNS = $(foreach c,$(SPEEDS),$(foreach p,0 1 2 3 4 5 6 7 8 9 a b 0s 1s 2s 3s 4s 5s 6s 7s 8s 9s as bs,$(OUT)/nvstage_$(c)_$(p).txt) $(foreach p,0 1 2 3 4 5 6 7 8 9,$(OUT)/boost_$(c)_$(p).txt))

test: $(OUT)/nvclk_test $(RUNS)
	$(OUT)/nvclk_test
	grep -H PROBLEM $(RUNS) | head -30
	! grep -q PROBLEM $(RUNS)
	@echo "all parts ran: $(words $(RUNS)), no problem"

$(OUT):
	mkdir -p $(OUT)
$(OUT)/nvclk_test: nvclk_test.c nvclk_core.h | $(OUT)
	gcc -O1 $(FLAGS) nvclk_test.c -o $@
$(OUT)/nvstage_test%: nvstage_test.c $(CORE) | $(OUT)
	gcc -DCYC=$*ul -O2 $(FLAGS) -fsanitize=undefined,address nvstage_test.c -o $@
$(OUT)/boost_test%: boost_test.c nv50_boost.h $(CORE) | $(OUT)
	gcc -DCYC=$*ul -O2 $(FLAGS) -fsanitize=undefined,address boost_test.c -o $@

.SECONDEXPANSION:
$(RUNS): $(OUT)/%.txt: $(OUT)/$$(word 1,$$(subst _, ,$$*))_test$$(word 2,$$(subst _, ,$$*))
	$< $(word 3,$(subst _, ,$*)) > $@ 2>&1 || echo "PROBLEM: exit code" >> $@

# the compiled test driver (build_test.sh DIR) under Wine: "make vxdrun DIR=..."
vxdrun: $(OUT)/vxdrun.exe
	for p in 1 2 3 4 5; do (WINEDEBUG=-all timeout 100 wine $(OUT)/vxdrun.exe $(DIR)/nvbst.vxd $(DIR)/nvbst.map $$p > $(OUT)/vxdrun_$$p.txt 2>&1 || echo "PROBLEM: exit code" >> $(OUT)/vxdrun_$$p.txt) & done; wait
	cat $(OUT)/vxdrun_[1-5].txt
	! grep -q PROBLEM $(OUT)/vxdrun_[1-5].txt
$(OUT)/vxdrun.exe: vxdrun.c nvmem_sim.h | $(OUT)
	i686-w64-mingw32-gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function vxdrun.c -o $@
