# eink-shim

E-Ink support shim, settings pages and QS tiles for the Boox Go 7 on LineageOS

## Using in a device tree

1. Check it out next to the device, such as in a local manifest:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<manifest>
    <project name="go7-lineage/eink-shim" path="hardware/onyx/eink" remote="github" revision="master" />
    ...
</manifest>
```

2. In `device.mk`, `PRODUCT_PACKAGES += libeink_shim`
3. In vendor props, `vendor.display.primary_mixer_stages=1` so every frame is one fullscreen plane
4. In `BoardConfig.mk`, `BOARD_VENDOR_SEPOLICY_DIRS += hardware/onyx/eink/sepolicy`
5. In `extract-files.py`, make composer load the shim first so that its libdrm symbols win:
   ```python
   'vendor/bin/hw/vendor.qti.hardware.display.composer-service': blob_fixup()
       .add_needed('libeink_shim.so'),
   ```

## Credits

Preview images and text in the settings app:

- [The Tetons - Snake River](https://commons.wikimedia.org/wiki/File:Adams_The_Tetons_and_the_Snake_River.jpg), Ansel Adams, 1942 (U.S. National Archives)
- [Pure and Remote View of Streams and Mountains](https://commons.wikimedia.org/wiki/File:%E6%BA%AA%E5%B1%B1%E6%B8%85%E8%BF%9C%E5%9B%BE.jpg), Xia Gui, c. 1200 (National Palace Museum, Taipei)
- [Kibo, Kilimanjaro](https://commons.wikimedia.org/wiki/File:ETH-BIB-Kibo-Kilimanjaroflug_1929-30-LBS_MH02-07-0564.tif), Walter Mittelholzer, 1930 (ETH Library Zurich)
- [Map of Yosemite Valley](https://commons.wikimedia.org/wiki/File:Yosemite_Valley_1918_1-24%2C000_-_PCL_Map_Collection_-_txu-pclmaps-topo-ca-yosemite_valley-1918.jpg), U.S. Geological Survey, 1918 (PCL Map Collection, University of Texas)
- [K2](https://commons.wikimedia.org/wiki/File:K2_sella_1909.jpg), Vittorio Sella, 1909
- [Alice's Adventures in Wonderland](https://archive.org/details/alicesadventur00carr), Lewis Carroll and John Tenniel, 1866; chapter I text from [Project Gutenberg](https://www.gutenberg.org/ebooks/11)

The book icon of the Settings entry is AOSP's [`ic_zen_mode_icon_book`](https://android.googlesource.com/platform/frameworks/base/+/refs/heads/main/core/res/res/drawable/ic_zen_mode_icon_book.xml), Apache License 2.0.
