TARGET = build/floppotron-jr.elf

.PHONY: flash clean distclean debug testnote

$TARGET: src/*.c src/*.h CMakeLists.txt
	mkdir -p build
	cd build
	cmake -B build -DCMAKE_BUILD_TYPE=Debug
	make -C build

flash: ${TARGET}
	sudo openocd -f interface/cmsis-dap.cfg -f target/rp2040.cfg -c "adapter speed 5000" -c "program ${TARGET} verify reset exit"

clean:
	make -C build clean

distclean:
	rm -rf build

debug-openocd: ${TARGET}
	sudo openocd -f interface/cmsis-dap.cfg -f target/rp2040.cfg -c "adapter speed 5000"

debug-gdb: ${TARGET}
	arm-none-eabi-gdb build/keytar.elf -x ./gdbinit

serial:
	minicom -b 115200 -o -D /dev/ttyACM0

testnote:
	aseqsend -p 128:0 "90 3c 7f"
	sleep 1
	aseqsend -p 128:0 "80 3c 7f"
