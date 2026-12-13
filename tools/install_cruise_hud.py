"""Prepare the cruise badge from a local FH2 UI.zip for an Azimuth installation."""

import argparse
from pathlib import Path
import xml.etree.ElementTree as ET
import zipfile

CONTROL = "Controls/HUDSpeedometerControl.xaml"
ANCHOR = '<ContentControl HorizontalAlignment="Center" VerticalAlignment="Center" Style="{StaticResource A_Style_ContentControl_Speedometer}"/>'
BADGE = """<Grid x:Name="EngineControlCruiseBadge" Width="110" Height="25"
              IsHitTestVisible="False" Opacity="0">
            <Grid.Style>
                <Style TargetType="Grid">
                    <Setter Property="HorizontalAlignment" Value="Center"/>
                    <Setter Property="VerticalAlignment" Value="Center"/>
                    <Setter Property="Margin" Value="170,-90,0,0"/>
                    <Style.Triggers>
                        <DataTrigger Binding="{Binding IsAnalog}" Value="True">
                            <Setter Property="Margin" Value="170,-250,0,0"/>
                        </DataTrigger>
                    </Style.Triggers>
                </Style>
            </Grid.Style>
            <StackPanel Orientation="Horizontal" VerticalAlignment="Center">
                <Border Background="#9930373D" Width="28" Height="25">
                    <Grid Width="23" Height="20">
                        <Path Data="M3,15 C0,6 8,1 14,4 C19,5 22,10 20,15 M12,12 L16,7 M11,15 L20,15"
                              Stroke="#FFC0C6CB" StrokeThickness="1.7" StrokeLineJoin="Round"/>
                        <Path x:Name="EngineControlCruiseLit"
                              Data="M3,15 C0,6 8,1 14,4 C19,5 22,10 20,15 M12,12 L16,7 M11,15 L20,15"
                              Stroke="#FF7EE3AE" StrokeThickness="1.7" StrokeLineJoin="Round" Opacity="0"/>
                    </Grid>
                </Border>
                <TextBlock x:Name="EngineControlCruiseSpeed" Margin="5,0,0,0"
                           FontSize="17" Foreground="White" VerticalAlignment="Center"/>
            </StackPanel>
        </Grid>"""


def read_nitro_control(dll):
    # Load only the PE resources. The stage does not execute the Nitro DLL.
    import ctypes
    from ctypes import wintypes

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    signatures = {
        "LoadLibraryExW": (wintypes.HMODULE, (wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD)),
        "FindResourceW": (wintypes.HRSRC, (wintypes.HMODULE, wintypes.LPCWSTR, ctypes.c_void_p)),
        "SizeofResource": (wintypes.DWORD, (wintypes.HMODULE, wintypes.HRSRC)),
        "LoadResource": (wintypes.HGLOBAL, (wintypes.HMODULE, wintypes.HRSRC)),
        "LockResource": (ctypes.c_void_p, (wintypes.HGLOBAL,)),
        "FreeLibrary": (wintypes.BOOL, (wintypes.HMODULE,)),
    }
    for name, (result, arguments) in signatures.items():
        function = getattr(kernel, name)
        function.restype = result
        function.argtypes = arguments

    module = kernel.LoadLibraryExW(str(dll.resolve()), None, 0x22)
    if not module:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        resource = kernel.FindResourceW(module, "HUDSPEEDOMETERCONTROL", 10)
        if not resource:
            raise ctypes.WinError(ctypes.get_last_error())
        data = kernel.LoadResource(module, resource)
        if not data:
            raise ctypes.WinError(ctypes.get_last_error())
        pointer = kernel.LockResource(data)
        size = kernel.SizeofResource(module, resource)
        if not pointer or not size:
            raise ValueError("The NitroSystem HUD resource was empty.")
        return ctypes.string_at(pointer, size).decode("utf-8-sig")
    finally:
        kernel.FreeLibrary(module)


def patch_control(source):
    if source.count(ANCHOR) != 1 or "EngineControlCruiseBadge" in source:
        raise ValueError(f"{CONTROL} has an unexpected layout.")
    normalized = source.replace("\r\n", "\n").replace("\r", "")
    patched = normalized.replace(ANCHOR, ANCHOR + "\n        " + BADGE)
    ET.fromstring(patched)
    return patched


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ui_zip", type=Path, help="Local FH2 Mount/media/UI.zip")
    parser.add_argument("azimuth", type=Path, help="FH2 Azimuth folder")
    parser.add_argument("--nitro-dll", type=Path, help="Local FnFNitro.dll when NitroSystem is enabled")
    args = parser.parse_args()
    if not (args.azimuth / "azimuth.exe").is_file() or not (args.azimuth / "fh2-mods").is_dir():
        parser.error("Choose an existing FH2 Azimuth folder.")
    if args.nitro_dll:
        source = read_nitro_control(args.nitro_dll)
    else:
        with zipfile.ZipFile(args.ui_zip) as archive:
            source = archive.read(CONTROL).decode("utf-8-sig")
    patched = patch_control(source)
    path = args.azimuth / "fh2-mods" / "FH2ANNAEngineControl" / "HUDSpeedometerControl.xaml"
    path.parent.mkdir(exist_ok=True)
    path.write_text(patched, encoding="utf-8")
    print(f"Installed the local cruise speedometer control at {path}")


if __name__ == "__main__":
    main()
