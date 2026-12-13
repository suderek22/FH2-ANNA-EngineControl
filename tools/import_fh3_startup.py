"""Install the BMW E92 M3 Forzavista startup cue from a local FH3 bank."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile
import wave

# FH3 Opus 1.0.125.0, GLB_Forzavista.bank. Subsongs are one-based in vgmstream.
# BMW_E92M3/AV_STARTUP -> nested event -> wave GUID 15e634e0-8824-4d18-ac90-87541615b0b1.
BANK_SHA256 = "139cafee5f73a8df26bd4f594520e5d73c1ef70abaade933fbc42bd888f0f7ee"
SUBSONG = 164
OUTPUT = Path("fh2-mods/FH2ANNAEngineControl/startup.wav")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bank", type=Path, help="Local FH3 GLB_Forzavista.bank")
    parser.add_argument("vgmstream", type=Path, help="Path to vgmstream-cli.exe")
    parser.add_argument("azimuth", type=Path, help="FH2 Azimuth folder")
    args = parser.parse_args()
    if not (args.azimuth / "azimuth.exe").is_file() or not (args.azimuth / "fh2-mods").is_dir():
        parser.error("Choose an existing FH2 Azimuth folder.")
    if hashlib.sha256(args.bank.read_bytes()).hexdigest() != BANK_SHA256:
        parser.error("The FH3 bank fingerprint differs from the verified Opus 1.0.125.0 bank.")

    destination = args.azimuth / OUTPUT
    destination.parent.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        decoded = Path(temp) / "startup.wav"
        subprocess.run(
            [str(args.vgmstream.resolve()), "-s", str(SUBSONG), "-i",
             "-o", str(decoded.resolve()), str(args.bank.resolve())],
            check=True,
        )
        with wave.open(str(decoded), "rb") as sound:
            format_info = (sound.getframerate(), sound.getnchannels(),
                           sound.getsampwidth(), sound.getnframes())
            if format_info != (48000, 1, 2, 48128):
                raise ValueError("The decoded startup cue does not match the verified stream format.")
        decoded.replace(destination)
    print(f"Installed FH3 BMW E92 M3 startup cue at {destination}")


if __name__ == "__main__":
    main()
