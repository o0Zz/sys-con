# Xbox Wireless Adapter
Microsoft's Xbox Wireless Adapter for Windows (`045e-02e6`, slim `045e-02fe`) connects up to 4
Xbox One / Series controllers without a cable, including the original Xbox One controller that
has no Bluetooth.

The adapter has no permanent firmware and you need to get it from Microsoft's driver package. The
firmware **depends on the adapter model**: the slim adapter's firmware runs on the original one but
breaks pairing ([#130](https://github.com/o0Zz/sys-con/issues/130)).

| Adapter | Driver package to download | `FW_ACC_00U.bin` SHA-256 |
|---|---|---|
| Original, large (`045e-02e6`) | [2017/03 package](http://download.windowsupdate.com/d/msdownload/update/driver/drvs/2017/03/2ea9591b-f751-442c-80ce-8f4692cdc67b_6b555a3a288153cf04aec6e03cba360afe2fce34.cab) | `080ce4091e53a4ef3e5fe29939f51fd91f46d6a88be6d67eb6e99a5723b3a223` |
| Slim (`045e-02fe`) | [2017/07 package](http://download.windowsupdate.com/c/msdownload/update/driver/drvs/2017/07/1cd6a87c-623f-4407-a52d-c31be49e925c_e19f60808bdcbfbd3c3df6be3e71ffc52e43261e.cab) | `48084d9fa53b9bb04358f3bb127b7495dc8f7bb0b3ca1437bd24ef2b6eabdf66` |

1. Download the package for your adapter from the link above.
2. Extract `FW_ACC_00U.bin` from it.
3. Copy it as is to the SD card: `/config/sys-con/FW_ACC_00U.bin`.
