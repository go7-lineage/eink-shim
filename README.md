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
4. In `BoardConfig.mk`, `BOARD_VENDOR_SEPOLICY_DIRS += hardware/onyx/eink/sepolicy`. Device policy must provide `ebc_device` for `/dev/ebc`
5. In `extract-files.py`, make composer load the shim first so that its libdrm symbols win:
   ```python
   'vendor/bin/hw/vendor.qti.hardware.display.composer-service': blob_fixup()
       .add_needed('libeink_shim.so'),
   ```

## Credits

Preview images and text in the settings app:

- [The Tetons - Snake River](https://commons.wikimedia.org/wiki/File:Adams_The_Tetons_and_the_Snake_River.jpg), Ansel Adams, 1942 (U.S. National Archives)
- [Charlie Parker, Tommy Potter, Miles Davis, Duke Jordan and Max Roach at the Three Deuces](https://commons.wikimedia.org/wiki/File:Charlie_Parker,_Tommy_Potter,_Miles_Davis,_Duke_Jordan,_Max_Roach_%28Gottlieb_06851%29.jpg), William P. Gottlieb, ca. 1947 (Library of Congress)
- [Waiting room of Union Station, Chicago](https://commons.wikimedia.org/wiki/File:Chicago_Union_Station_1943_v2.jpg), Jack Delano, 1943 (Library of Congress)
- [Alice's Adventures in Wonderland](https://archive.org/details/alicesadventur00carr), Lewis Carroll and John Tenniel, 1866; chapter I text from [Project Gutenberg](https://www.gutenberg.org/ebooks/11)
- [Roundhouse wipers, Clinton, Iowa](https://commons.wikimedia.org/wiki/File:Roundhouse_wipers.jpg), Jack Delano, 1943 (Library of Congress)
- [Melencolia I](https://www.metmuseum.org/art/collection/search/336228), Albrecht Dürer, 1514 (The Metropolitan Museum of Art)
- [Map of Yosemite Valley](https://commons.wikimedia.org/wiki/File:Yosemite_Valley_1918_1-24%2C000_-_PCL_Map_Collection_-_txu-pclmaps-topo-ca-yosemite_valley-1918.jpg), U.S. Geological Survey, 1918 (PCL Map Collection, University of Texas)

The book icon of the Settings entry is AOSP's [`ic_zen_mode_icon_book`](https://android.googlesource.com/platform/frameworks/base/+/refs/heads/main/core/res/res/drawable/ic_zen_mode_icon_book.xml), Apache License 2.0.
