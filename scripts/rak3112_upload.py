Import("env")

# ESP32-S3 USB Serial/JTAG on this board loses communication with the esptool stub.
flags = list(env["UPLOADERFLAGS"])
flags.insert(flags.index("write_flash"), "--no-stub")
flags.remove("-z")
env.Replace(UPLOADERFLAGS=flags)
