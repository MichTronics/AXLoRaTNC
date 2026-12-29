from SCons.Script import Copy

Import("env")

# ESP32-S3 USB Serial/JTAG on this board loses communication with the esptool stub.
flags = list(env["UPLOADERFLAGS"])
flags.insert(flags.index("write_flash"), "--no-stub")
flags.remove("-z")
env.Replace(UPLOADERFLAGS=flags)

# Ship the same OTA selection image as PlatformIO's serial uploader.
ota_image = next(path for offset, path in env["FLASH_EXTRA_IMAGES"] if offset == "0xe000")
ota_binary = env.Command("$BUILD_DIR/boot_app0.bin", env.subst(ota_image), Copy("$TARGET", "$SOURCE"))
env.Depends("$BUILD_DIR/${PROGNAME}.bin", ota_binary)
