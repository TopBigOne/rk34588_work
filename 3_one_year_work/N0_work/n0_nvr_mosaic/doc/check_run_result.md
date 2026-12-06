
* M2 result
```shell
# 先进到工程根目录，下面的 temp/ 都是相对这个目录的（Mac 上的 temp 文件夹，不是板子上的）
cd /Users/dev/Documents/AV/rk_work/3_one_year_work/N0_work/n0_nvr_mosaic
rm -f temp/mosaic_m2_snapshots.yuv   # 删掉上次拉回来的旧文件；不存在也不报错（-f）。只删这一个文件，不动 temp/ 目录
adb pull /userdata/av/mosaic_m2_snapshots.yuv temp/
ls -l temp/mosaic_m2_snapshots.yuv   # 应该是 6220800 字节 = 2 × 1920×1080×1.5
ffplay -f rawvideo -pixel_format nv12 -video_size 1920x1080 temp/mosaic_m2_snapshots.yuv
```