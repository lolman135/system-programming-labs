IMAGE       ?= stm32-build
WOKWI_CLI   ?= wokwi-cli
SIM_TIMEOUT ?= 600000
PYTHON      ?= python3

DOCKER_RUN = docker run --rm -v "$(CURDIR)":/workspace -w /workspace \
             --user $$(id -u):$$(id -g) $(IMAGE)

.DEFAULT_GOAL := build
.PHONY: build clean image flash monitor selftest sim-test decode test check-deps lint check-wokwi scenarios metrics mem compare variant

image:
	docker build -t $(IMAGE) docker/

build:
	$(DOCKER_RUN) make -C firmware -f build.mk all

clean:
	$(DOCKER_RUN) make -C firmware -f build.mk clean
	rm -f wokwi.vcd
test:
	$(DOCKER_RUN) make -C tests -f host.mk all

decode:
	$(DOCKER_RUN) python3 tools/decode.py

check-deps:
	$(PYTHON) tools/check_deps.py firmware

lint: check-wokwi
	$(WOKWI_CLI) lint .

flash: build check-wokwi
	$(WOKWI_CLI) --timeout 8000 --expect-text "SELFTEST END" --fail-text " FAIL " .

selftest: build check-wokwi
	$(WOKWI_CLI) --timeout 8000 --timeout-exit-code 0 --serial-log-file docs/captures/selftest.log --expect-text "READY" .

sim-test: build check-wokwi
	@for s in tests/sim/*.yaml; do echo "== $$s"; $(WOKWI_CLI) --quiet --timeout 20000 --scenario $$s . >/dev/null || exit 1; done; echo "sim-test: all scenarios passed"

scenarios: build check-wokwi
	$(PYTHON) tools/scenarios.py $(S)

metrics:
	$(DOCKER_RUN) python3 tools/metrics.py

compare:
	$(DOCKER_RUN) sh -c 'mkdir -p firmware/build-size && sed "s/LENGTH = 32K/LENGTH = 64K/" firmware/STM32C031xx_FLASH.ld > firmware/build-size/size.ld && make -C firmware -f build.mk BUILD_DIR=build-size LTO= LDSCRIPT=build-size/size.ld all >/dev/null && python3 tools/compare.py'

variant:
	$(DOCKER_RUN) make -C firmware -f build.mk all BUILD_DIR=build-$(VARIANT) EXTRA_CFLAGS="$(VFLAGS)"

mem: build
	$(DOCKER_RUN) sh -c 'make -C firmware -f build.mk BUILD_DIR=build-mem LTO= EXTRA_CFLAGS=-fstack-usage objects >/dev/null && python3 tools/mem.py'

monitor: check-wokwi
	$(WOKWI_CLI) --interactive --timeout $(SIM_TIMEOUT) .

check-wokwi:
	@command -v $(WOKWI_CLI) >/dev/null || { echo "wokwi-cli not found: curl -L https://wokwi.com/ci/install.sh | sh"; exit 1; }
	@test -n "$$WOKWI_CLI_TOKEN" || { echo "WOKWI_CLI_TOKEN is not set: https://wokwi.com/dashboard/ci"; exit 1; }
