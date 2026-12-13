"""Install the FH3 Forzavista startup library from a local game installation."""
import argparse
import csv
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import wave

# FH3 Opus 1.0.125.0, GLB_Forzavista.bank. Subsongs are one-based in vgmstream.
BANK_SHA256 = "139cafee5f73a8df26bd4f594520e5d73c1ef70abaade933fbc42bd888f0f7ee"
CATALOG = Path(__file__).with_name("fh3_startup_profiles.csv")
OUTPUT = Path("fh2-mods/FH2ANNAEngineControl")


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

    with CATALOG.open(newline="") as file:
        streams = [int(row["stream"]) for row in csv.DictReader(file)]
    if len(set(streams)) != len(streams) or len(streams) < 24:
        raise ValueError("The starter catalog needs at least 24 distinct streams.")

    destination = args.azimuth / OUTPUT
    destination.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination) as temp:
        staging = Path(temp)
        for stream in streams:
            decoded = staging / f"startup-{stream:03d}.wav"
            subprocess.run(
                [str(args.vgmstream.resolve()), "-s", str(stream), "-i",
                 "-o", str(decoded.resolve()), str(args.bank.resolve())],
                check=True,
                stdout=subprocess.DEVNULL,
            )
            with wave.open(str(decoded), "rb") as sound:
                if (sound.getnchannels() not in (1, 2) or sound.getsampwidth() != 2 or
                        not 0.1 <= sound.getnframes() / sound.getframerate() <= 6):
                    raise ValueError(f"Unexpected audio format for stream {stream}.")
        shutil.copyfile(CATALOG, staging / "profiles.csv")
        for stream in streams:
            clip = f"startup-{stream:03d}.wav"
            (staging / clip).replace(destination / clip)
        (staging / "profiles.csv").replace(destination / "profiles.csv")
    print(f"Installed {len(streams)} FH3 Forzavista starter cues at {destination}")


if __name__ == "__main__":
    main()
