"""Prepare the cruise badge from a local FH2 UI.zip for an Azimuth installation."""

import argparse
from pathlib import Path
import xml.etree.ElementTree as ET
import zipfile

CONTROL = "Controls/HUDSpeedometerControl.xaml"
ANCHOR = '<ContentControl HorizontalAlignment="Center" VerticalAlignment="Center" Style="{StaticResource A_Style_ContentControl_Speedometer}"/>'
DIAL = (
    "M13,3.8 C18.1,3.8 22.2,7.9 22.2,13 C22.2,18.1 18.1,22.2 13,22.2 "
    "C7.9,22.2 3.8,18.1 3.8,13 C3.8,7.9 7.9,3.8 13,3.8 Z "
    "M13,4 L13,5.7 M19.4,6.6 L18.2,7.8 M22,13 L20.3,13 M19.4,19.4 L18.2,18.2 "
    "M13,22 L13,20.3 M6.6,19.4 L7.8,18.2 M4,13 L5.7,13 M6.6,6.6 L7.8,7.8 "
    "M13,13 L9.3,9.3 M12.4,13 C12.4,12.2 13.6,12.2 13.6,13 C13.6,13.8 12.4,13.8 12.4,13 Z "
    "M1.3,1.3 L5.4,5.4 M2.8,5.4 L5.4,5.4 L5.4,2.8"
)
BADGE = f"""<Grid x:Name="EngineControlCruiseBadge" Width="110" Height="25"
              IsHitTestVisible="False" Opacity="0">
            <Grid.Style>
                <Style TargetType="Grid">
                    <Setter Property="HorizontalAlignment" Value="Center"/>
                    <Setter Property="VerticalAlignment" Value="Center"/>
                    <Setter Property="Margin" Value="-166,-86,0,0"/>
                    <Style.Triggers>
                        <DataTrigger Binding="{{Binding IsAnalog}}" Value="True">
                            <Setter Property="Margin" Value="40,206,0,0"/>
                        </DataTrigger>
                    </Style.Triggers>
                </Style>
            </Grid.Style>
            <StackPanel Orientation="Horizontal" VerticalAlignment="Center">
                <Grid Width="24" Height="24">
                    <Path Data="{DIAL}" Stroke="#FFD7DCDF" StrokeThickness="1.7" StrokeLineJoin="Round"/>
                    <Path x:Name="EngineControlCruiseLit" Data="{DIAL}" Stroke="#FF7EE3AE"
                          StrokeThickness="1.7" StrokeLineJoin="Round" Opacity="0"/>
                </Grid>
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
