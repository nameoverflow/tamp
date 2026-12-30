SIDRA ?= sidra
MACOS_ENV := MACOSX_DEPLOYMENT_TARGET=14.0

.PHONY: check verify test bench bench-wave2b bench-wave2c release app smoke clean

check:
	$(MACOS_ENV) $(SIDRA) check

verify:
	$(MACOS_ENV) $(SIDRA) verify --check-wired --timeout 15000

test:
	$(MACOS_ENV) $(SIDRA) test

bench:
	$(MACOS_ENV) $(SIDRA) test --timeout 180 tests/bench_wave2a.sdr

bench-wave2b:
	$(MACOS_ENV) $(SIDRA) test --release --contracts=erase --timeout 300 tests/bench_wave2b.sdr

bench-wave2c:
	$(MACOS_ENV) $(SIDRA) test --release --contracts=erase --timeout 300 tests/bench_wave2c.sdr

release:
	mkdir -p build
	$(MACOS_ENV) $(SIDRA) build --target native --release -o build/tamp

app: release
	mkdir -p build/Tamp.app/Contents/MacOS
	cp build/tamp build/Tamp.app/Contents/MacOS/tamp
	printf '%s\n' \
	  '<?xml version="1.0" encoding="UTF-8"?>' \
	  '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
	  '<plist version="1.0"><dict>' \
	  '<key>CFBundleName</key><string>Tamp</string>' \
	  '<key>CFBundleDisplayName</key><string>Tamp</string>' \
	  '<key>CFBundleIdentifier</key><string>org.sidralang.tamp</string>' \
	  '<key>CFBundleVersion</key><string>0.1.0</string>' \
	  '<key>CFBundleShortVersionString</key><string>0.1.0</string>' \
	  '<key>CFBundleExecutable</key><string>tamp</string>' \
	  '<key>CFBundlePackageType</key><string>APPL</string>' \
	  '<key>NSHighResolutionCapable</key><true/>' \
	  '<key>LSMinimumSystemVersion</key><string>14.0</string>' \
	  '</dict></plist>' > build/Tamp.app/Contents/Info.plist
	codesign --force --sign - build/Tamp.app

smoke: release
	./build/tamp --smoke

clean:
	rm -rf build
