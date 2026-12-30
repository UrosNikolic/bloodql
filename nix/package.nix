# The finished program that everybody downloads, made to run where Nix keeps the libraries.
# tools/nix.py brings a new version into release.json after it is out.
{
  lib,
  stdenv,
  fetchurl,
  autoPatchelfHook,
  copyDesktopItems,
  makeDesktopItem,
  makeBinaryWrapper,
  dbus,
  fontconfig,
  freetype,
  harfbuzz,
  libGL,
  libnotify,
  libsecret,
  libxcb,
  libxkbcommon,
  linux-pam,
  openssh,
  vulkan-loader,
  wayland,
  xdg-utils,
}:

let
  release = lib.importJSON ./release.json;
in
stdenv.mkDerivation {
  pname = "bloodql";
  inherit (release) version;

  src = fetchurl {
    url = "https://bloodql.com/releases/${release.version}/BloodQL-linux-x86_64.tar.gz";
    inherit (release) hash;
  };

  nativeBuildInputs = [
    autoPatchelfHook
    copyDesktopItems
    makeBinaryWrapper
  ];

  buildInputs = [
    fontconfig
    freetype
    harfbuzz
    libxcb
    libxkbcommon
    stdenv.cc.cc.lib
    wayland
  ];

  # The program opens these by name while it runs, so nothing in the file says that it needs them.
  appendRunpaths = [
    (lib.makeLibraryPath [
      dbus
      fontconfig
      libGL
      linux-pam
      vulkan-loader
    ])
  ];

  dontConfigure = true;
  dontBuild = true;
  dontStrip = true;

  installPhase = ''
    runHook preInstall

    mkdir -p $out/lib/bloodql $out/share/licenses
    cp -r bloodql lib assets licences $out/lib/bloodql/
    # This word tells the app that something else brings new versions.
    echo manager > $out/lib/bloodql/package.txt
    ln -s $out/lib/bloodql/licences $out/share/licenses/bloodql
    install -Dm644 assets/icon.png $out/share/icons/hicolor/512x512/apps/bloodql.png
    install -Dm644 assets/icon.svg $out/share/icons/hicolor/scalable/apps/bloodql.svg

    # Last in PATH, so the ones of the person go first.
    makeWrapper $out/lib/bloodql/bloodql $out/bin/bloodql --suffix PATH : ${
      lib.makeBinPath [
        libnotify
        libsecret
        openssh
        xdg-utils
      ]
    }

    runHook postInstall
  '';

  # The same entry as in packaging/linux/install.
  desktopItems = [
    (makeDesktopItem {
      name = "bloodql";
      desktopName = "BloodQL";
      comment = "The fastest open source database GUI";
      exec = "bloodql %u";
      icon = "bloodql";
      mimeTypes = [
        "x-scheme-handler/bloodql"
        "application/vnd.sqlite3"
        "application/x-sqlite3"
        "application/sql"
        "text/x-sql"
      ];
      categories = [
        "Development"
        "Database"
      ];
      keywords = [
        "sql"
        "postgres"
        "mysql"
        "mariadb"
        "sqlite"
        "clickhouse"
        "database"
      ];
      startupWMClass = "BloodQL";
    })
  ];

  meta = {
    description = "Desktop client for PostgreSQL, MySQL, MariaDB, SQL Server, SQLite, DuckDB, ClickHouse, Convex and Trino";
    homepage = "https://bloodql.com";
    downloadPage = "https://github.com/UrosNikolic/bloodql";
    license = with lib.licenses; [
      mit
      # The fonts
      ofl
    ];
    mainProgram = "bloodql";
    platforms = [ "x86_64-linux" ];
    sourceProvenance = [ lib.sourceTypes.binaryNativeCode ];
  };
}
