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
	test -f assets/AppIcon.icns
	rm -rf build/Tamp.app
	mkdir -p build/Tamp.app/Contents/MacOS build/Tamp.app/Contents/Resources
	cp build/tamp build/Tamp.app/Contents/MacOS/tamp
	cp assets/AppIcon.icns build/Tamp.app/Contents/Resources/AppIcon.icns
	printf '%s\n' \
	  '<?xml version="1.0" encoding="UTF-8"?>' \
	  '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
	  '<plist version="1.0"><dict>' \
	  '<key>CFBundleName</key><string>Tamp</string>' \
	  '<key>CFBundleDisplayName</key><string>Tamp</string>' \
	  '<key>CFBundleIdentifier</key><string>org.sidralang.tamp</string>' \
	  '<key>CFBundleVersion</key><string>0.1.1</string>' \
	  '<key>CFBundleShortVersionString</key><string>0.1.1</string>' \
	  '<key>CFBundleExecutable</key><string>tamp</string>' \
	  '<key>CFBundleIconFile</key><string>AppIcon</string>' \
	  '<key>CFBundlePackageType</key><string>APPL</string>' \
	  '<key>NSHighResolutionCapable</key><true/>' \
	  '<key>LSMinimumSystemVersion</key><string>14.0</string>' \
	  '<key>CFBundleDocumentTypes</key><array>' \
	  '  <dict>' \
	  '    <key>CFBundleTypeName</key><string>Text and Source Document</string>' \
	  '    <key>CFBundleTypeRole</key><string>Editor</string>' \
	  '    <key>LSHandlerRank</key><string>Alternate</string>' \
	  '    <key>LSItemContentTypes</key><array>' \
	  '      <string>public.plain-text</string>' \
	  '      <string>public.text</string>' \
	  '      <string>public.source-code</string>' \
	  '      <string>public.json</string>' \
	  '      <string>public.yaml</string>' \
	  '      <string>public.xml</string>' \
	  '      <string>public.data</string>' \
	  '      <string>public.item</string>' \
	  '      <string>public.folder</string>' \
	  '    </array>' \
	  '  </dict>' \
	  '</array>' \
	  '</dict></plist>' > build/Tamp.app/Contents/Info.plist
	touch build/Tamp.app
	codesign --force --deep --sign - build/Tamp.app
	codesign --verify --deep --strict build/Tamp.app

smoke: release
	./build/tamp --smoke

clean:
	rm -rf build
