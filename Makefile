BUILD ?= build
PY ?= python3
EVIDENCE ?= evidence
ARCHIVE ?= ../test-clean.tar.gz
.PHONY: bootstrap test demo acceptance verify release docs

bootstrap:
	cmake -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=Release
	cmake --build $(BUILD) --parallel 4

test: bootstrap
	ctest --test-dir $(BUILD) --output-on-failure
	$(PY) tests/cli.py $(BUILD)/timbre

demo: bootstrap
	$(BUILD)/timbre demo $(BUILD)/vowel.wav --profile presets/arc.dial

acceptance: test
	$(PY) research/campaign.py "$(ARCHIVE)" "$(EVIDENCE)" --binary $(BUILD)/timbre

verify:
	$(PY) research/verify.py "$(EVIDENCE)" --binary $(BUILD)/timbre
	$(PY) research/negative.py "$(EVIDENCE)"

docs:
	python3 docs/render.py

release:
	python3 tools/release.py "$(TAG)" "$(ARCHIVE)" "$(STAGE)"
