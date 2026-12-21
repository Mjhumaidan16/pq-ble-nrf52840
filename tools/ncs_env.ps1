# NCS toolchain environment. Safe to dot-source many times: the toolchain is added to PATH only once
# (adding it on every script run made PATH exceed cmd.exe's ~8190-character limit, and 'west' vanished).
# drop duplicate PATH entries (repairs a window where an older version of this file already bloated PATH)
$ENV:PATH = (($ENV:PATH -split ';') | Where-Object { $_ } | Select-Object -Unique) -join ';'
if (-not ($ENV:PATH -like '*C:\ncs\toolchains\5f5ef0cea0\opt\bin\Scripts*')) {
    $ENV:PATH = "C:\ncs\toolchains\5f5ef0cea0;C:\ncs\toolchains\5f5ef0cea0\mingw64\bin;C:\ncs\toolchains\5f5ef0cea0\bin;C:\ncs\toolchains\5f5ef0cea0\opt\bin;C:\ncs\toolchains\5f5ef0cea0\opt\bin\Scripts;C:\ncs\toolchains\5f5ef0cea0\opt\nanopb\generator-bin;C:\ncs\toolchains\5f5ef0cea0\nrfutil\bin;C:\ncs\toolchains\5f5ef0cea0\opt\zephyr-sdk\gnu\arm-zephyr-eabi\bin;C:\ncs\toolchains\5f5ef0cea0\opt\zephyr-sdk\gnu\riscv64-zephyr-elf\bin;${ENV:PATH}"
}
$ENV:PYTHONPATH = "C:\ncs\toolchains\5f5ef0cea0\opt\bin;C:\ncs\toolchains\5f5ef0cea0\opt\bin\Lib;C:\ncs\toolchains\5f5ef0cea0\opt\bin\Lib\site-packages"
$ENV:NRFUTIL_HOME = "C:\ncs\toolchains\5f5ef0cea0\nrfutil\home"
$ENV:ZEPHYR_TOOLCHAIN_VARIANT = "zephyr/gnu"
$ENV:ZEPHYR_SDK_INSTALL_DIR = "C:\ncs\toolchains\5f5ef0cea0\opt\zephyr-sdk"
