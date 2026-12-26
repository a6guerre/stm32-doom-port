# Milestones

The goal of this document is to break down the doom port project into smaller, moduler sub-tasks that
build off each other to provide structure to the project and facilitate project objectives. 

## M1: Prove that we can read files from a FAT32 USB device over USB-OTG

branch name: usb-otg-bringup

Be able to:
- Configure the boards device tree to use the USB-OTG peripheral.
- Be able to read an arbitrary file and hexdump its contents over serial. Compare the contents to what the host can already reliably output.
- Be able to load a texture or sprite from WAD from the mass media over USB-OTG and stream properties over serial.
  - This will also require knowledge of how textures/sprites and assets need to be read from WAD. (At what offset do certain assests live in WAD? etc).

## M2: Use LCD driver + display engine + configure Zephyr device tree to display image on LCD

branch name: display-bringup


- Display a statically defined image on LCD
- Load a texture/sprite or asset from WAD and display on screen, crop to match resolution accordingly.
