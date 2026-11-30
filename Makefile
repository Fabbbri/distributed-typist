CC = cc
MPICC ?= mpicc
MPIEXEC ?= mpirun
MPI_FLAGS ?= --oversubscribe --tag-output
AR ?= ar
CMAKE ?= cmake
KERNEL_BUILD ?= /lib/modules/$(shell uname -r)/build
PICO_SDK_PATH ?=
USB_VID ?=
USB_PID ?=
USB_POWER_MA ?=
FIRMWARE_BUILD ?= build/pico
FIRMWARE_CMAKE_FLAGS ?=
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -D_FILE_OFFSET_BITS=64 -Icommon
CFLAGS ?= -std=c11 -O2
CFLAGS += -Wall -Wextra -Wpedantic

ADDRESS ?= 127.0.0.1
PORT ?= 5000
INPUT_DIR ?= input
OUTPUT_FILE ?= output/cifrado.bin
KEY_FILE ?= keys/client.key
PLAIN_FILE ?= output/descifrado.txt
COUNTS_FILE ?= output/conteos.txt
ARM_DEVICE ?=
THREE_HOST_RUNNER ?= build/three-host/run-current.sh

.PHONY: all client server cluster-server keygen test test-mpi test-cluster clean \
        hardware-library driver firmware test-hardware test-arm-terminal test-arm-result \
        test-cluster-arm clean-driver run

all: bin/client bin/server

# Reutilizar la versión de OpenMPI compatible con las tres computadoras.
run: MPICC = $(CURDIR)/build/openmpi-4.1.6/bin/mpicc
run: bin/client bin/clusterServer
	@ADDRESS="$(ADDRESS)" PORT="$(PORT)" INPUT_DIR="$(INPUT_DIR)" \
		KEY_FILE="$(KEY_FILE)" OUTPUT_FILE="$(OUTPUT_FILE)" \
		PLAIN_FILE="$(PLAIN_FILE)" COUNTS_FILE="$(COUNTS_FILE)" \
		ARM_DEVICE="$(ARM_DEVICE)" THREE_HOST_RUNNER="$(THREE_HOST_RUNNER)" \
		bash tools/runTerminals.sh

client: bin/client
	TYPIST_KEY_FILE="$(KEY_FILE)" exec ./bin/client --interactive "$(ADDRESS)" "$(PORT)" "$(INPUT_DIR)"

server: bin/server
	mkdir -p "$$(dirname -- "$(OUTPUT_FILE)")"
	exec ./bin/server "$(ADDRESS)" "$(PORT)" "$(OUTPUT_FILE)"

cluster-server: bin/clusterServer
	mkdir -p "$$(dirname -- "$(OUTPUT_FILE)")" "$$(dirname -- "$(PLAIN_FILE)")" \
		"$$(dirname -- "$(COUNTS_FILE)")"
	$(if $(strip $(ARM_DEVICE)),TYPIST_ARM_TERMINAL="$${TYPIST_ARM_TERMINAL:-$$(tty)}") \
		exec $(MPIEXEC) $(MPI_FLAGS) $(if $(strip $(ARM_DEVICE)),--stdin none) \
		-np 3 ./bin/clusterServer "$(ADDRESS)" "$(PORT)" \
		"$(OUTPUT_FILE)" "$(PLAIN_FILE)" "$(COUNTS_FILE)" "$(KEY_FILE)" \
		$(if $(strip $(ARM_DEVICE)),--arm "$(ARM_DEVICE)")

keygen:
	mkdir -p "$$(dirname -- "$(KEY_FILE)")"
	(umask 077; set -C; openssl rand 32 >"$(KEY_FILE)")

bin/client: client/client.c client/client.h common/protocol.c common/protocol.h \
            common/crypto.c common/crypto.h | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) client/client.c common/protocol.c common/crypto.c \
		$(LDFLAGS) $(LDLIBS) -lcrypto -o $@

bin/server: server/main.c server/server.c server/server.h common/protocol.c \
            common/protocol.h common/crypto.h | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) server/main.c server/server.c common/protocol.c \
		$(LDFLAGS) $(LDLIBS) -o $@

bin/clusterServer: server/cluster.c server/server.c server/server.h server/wordCount.c \
                   server/wordCount.h common/protocol.c common/protocol.h \
                   common/crypto.c common/crypto.h server/armOutput.c server/armOutput.h \
                   library/armSequence.h build/libtypist.a | bin
	$(MPICC) $(CPPFLAGS) $(CFLAGS) -Ilibrary -Iinclude -pthread \
		server/cluster.c server/server.c server/wordCount.c server/armOutput.c \
		common/protocol.c common/crypto.c build/libtypist.a \
		$(LDFLAGS) $(LDLIBS) -lcrypto -o $@

bin/tcpPeer: tests/tcpPeer.c common/protocol.c common/protocol.h common/crypto.c common/crypto.h | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/tcpPeer.c common/protocol.c common/crypto.c \
		$(LDFLAGS) $(LDLIBS) -lcrypto -o $@

bin/cryptoCheck: tests/cryptoCheck.c common/crypto.c common/crypto.h common/protocol.h | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/cryptoCheck.c common/crypto.c \
		$(LDFLAGS) $(LDLIBS) -lcrypto -o $@

bin/cryptoCharacterTest: tests/cryptoCharacterTest.c common/crypto.c common/crypto.h \
                       common/protocol.h | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/cryptoCharacterTest.c common/crypto.c \
		$(LDFLAGS) -Wl,--wrap=EVP_EncryptUpdate $(LDLIBS) -lcrypto -o $@

bin/mpiSmoke: tests/mpiSmoke.c | bin
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $< $(LDFLAGS) $(LDLIBS) -o $@

build/armDevice.o: library/armDevice.c library/armDevice.h include/typistIoctl.h \
                   include/typistUsbProtocol.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -Iinclude -Ilibrary -c library/armDevice.c -o $@

build/armSequence.o: library/armSequence.c library/armSequence.h library/armDevice.h \
                     include/typistUsbProtocol.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -Iinclude -Ilibrary -c library/armSequence.c -o $@

build/libtypist.a: build/armDevice.o build/armSequence.o
	$(AR) rcs $@ $^

bin/armStatus: tools/armStatus.c library/armDevice.h build/libtypist.a | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -Ilibrary -Iinclude tools/armStatus.c build/libtypist.a \
		$(LDFLAGS) $(LDLIBS) -o $@

bin/armKey: tools/armKey.c library/armDevice.h include/typistArmCalibration.h build/libtypist.a | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -Ilibrary -Iinclude tools/armKey.c build/libtypist.a \
		$(LDFLAGS) $(LDLIBS) -o $@

bin/armControlTest: tests/armControlTest.c firmware/pico/armControl.c \
                    firmware/pico/armControl.h include/typistUsbProtocol.h \
                    include/typistArmCalibration.h | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -Iinclude -Ifirmware/pico tests/armControlTest.c \
		firmware/pico/armControl.c $(LDFLAGS) $(LDLIBS) -o $@

bin/armKeyPeer: tools/armKey.c tests/armKeyPeer.c firmware/pico/armControl.c \
                firmware/pico/armControl.h include/typistArmCalibration.h \
                include/typistIoctl.h library/armDevice.h build/libtypist.a | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -Iinclude -Ilibrary -Ifirmware/pico tools/armKey.c \
		tests/armKeyPeer.c firmware/pico/armControl.c build/libtypist.a \
		$(LDFLAGS) -Wl,--wrap=ioctl $(LDLIBS) -o $@

bin/armDeviceTest: tests/armDeviceTest.c firmware/pico/statusProtocol.c \
                   firmware/pico/statusProtocol.h include/typistIoctl.h \
                   include/typistUsbProtocol.h library/armDevice.h build/libtypist.a | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -Iinclude -Ilibrary -Ifirmware/pico tests/armDeviceTest.c \
		firmware/pico/statusProtocol.c build/libtypist.a \
		$(LDFLAGS) -Wl,--wrap=ioctl $(LDLIBS) -o $@

bin/armSequenceTest: tests/armSequenceTest.c library/armSequence.h build/libtypist.a \
                     firmware/pico/armControl.c firmware/pico/armControl.h \
                     include/typistArmCalibration.h | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -Iinclude -Ilibrary -Ifirmware/pico \
		tests/armSequenceTest.c firmware/pico/armControl.c build/libtypist.a \
		$(LDFLAGS) -Wl,--wrap=ioctl -Wl,--wrap=clock_gettime $(LDLIBS) -o $@

bin/armResult: tools/armResult.c server/armOutput.c server/armOutput.h \
               library/armSequence.h build/libtypist.a | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -Ilibrary -Iinclude -Iserver -pthread \
		tools/armResult.c server/armOutput.c build/libtypist.a $(LDFLAGS) $(LDLIBS) -o $@

bin/armResultPeer: tools/armResult.c server/armOutput.c server/armOutput.h \
                   library/armSequence.h tests/armKeyPeer.c firmware/pico/armControl.c \
                   firmware/pico/armControl.h include/typistArmCalibration.h build/libtypist.a | bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -Ilibrary -Iinclude -Iserver -Ifirmware/pico -pthread \
		tools/armResult.c server/armOutput.c tests/armKeyPeer.c firmware/pico/armControl.c \
		build/libtypist.a $(LDFLAGS) -Wl,--wrap=ioctl $(LDLIBS) -o $@

bin/clusterServerPeer: server/cluster.c server/server.c server/wordCount.c server/armOutput.c \
                       server/armOutput.h library/armSequence.h tests/armKeyPeer.c \
                       firmware/pico/armControl.c firmware/pico/armControl.h \
                       include/typistArmCalibration.h include/typistUsbProtocol.h \
                       common/protocol.c common/protocol.h common/crypto.c common/crypto.h \
                       build/libtypist.a | bin
	$(MPICC) $(CPPFLAGS) $(CFLAGS) -Ilibrary -Iinclude -Ifirmware/pico -pthread \
		server/cluster.c server/server.c server/wordCount.c server/armOutput.c \
		tests/armKeyPeer.c firmware/pico/armControl.c common/protocol.c common/crypto.c \
		build/libtypist.a $(LDFLAGS) -Wl,--wrap=ioctl $(LDLIBS) -lcrypto -o $@

hardware-library: build/libtypist.a bin/armStatus bin/armKey bin/armResult

driver:
	$(MAKE) -C "$(KERNEL_BUILD)" M="$(CURDIR)/driver" modules

firmware:
	$(CMAKE) -S firmware/pico -B "$(FIRMWARE_BUILD)" -DPICO_BOARD=pico -DPICO_PLATFORM=rp2040 \
		-DPICO_SDK_PATH="$(PICO_SDK_PATH)" -DTYPIST_USB_VID="$(USB_VID)" \
		-DTYPIST_USB_PID="$(USB_PID)" -DTYPIST_USB_POWER_MA="$(USB_POWER_MA)" \
		$(FIRMWARE_CMAKE_FLAGS)
	$(CMAKE) --build "$(FIRMWARE_BUILD)"

test-hardware: bin/armDeviceTest bin/armControlTest bin/armSequenceTest
	./bin/armDeviceTest
	./bin/armControlTest
	./bin/armSequenceTest

test-arm-terminal: bin/armKeyPeer
	python3 tests/armKeyTerminal.py

test-arm-result: bin/armResultPeer
	python3 tests/armResultTerminal.py

test-cluster-arm: bin/clusterServerPeer bin/client
	MPIEXEC="$(MPIEXEC)" python3 tests/clusterArm.py

clean-driver:
	$(MAKE) -C "$(KERNEL_BUILD)" M="$(CURDIR)/driver" clean

build:
	mkdir -p $@

bin:
	mkdir -p $@

test: all bin/tcpPeer bin/cryptoCheck bin/cryptoCharacterTest
	bash tests/run.sh

test-mpi: bin/mpiSmoke
	$(MPIEXEC) $(MPI_FLAGS) -np 3 ./bin/mpiSmoke

test-cluster: bin/client bin/clusterServer bin/tcpPeer bin/cryptoCheck
	MPIEXEC="$(MPIEXEC)" bash tests/cluster.sh

clean:
	rm -f bin/client bin/server bin/tcpPeer bin/cryptoCheck bin/cryptoCharacterTest
	rm -f bin/mpiSmoke
	rm -f bin/clusterServer
	rm -f bin/armStatus bin/armDeviceTest build/armDevice.o build/libtypist.a
	rm -f bin/armKey bin/armControlTest
	rm -f bin/armKeyPeer
	rm -f bin/armResult build/armSequence.o
	rm -f bin/armSequenceTest
	rm -f bin/armResultPeer bin/clusterServerPeer
