import sys.io.File;
class Main {
    static function main() {
        File.saveContent("cursor.bin", "abcdef");
        var f = File.read("cursor.bin");
        f.seek(-1, SeekBegin);
        trace(f.tell(), f.readAll().toString(), f.tell());
        f.seek(0, SeekBegin);
        trace(f.readByte(), f.tell());
        f.seek(-2, SeekCur);
        trace(f.tell(), f.readAll().length);
        f.seek(-2, SeekEnd);
        trace(f.readAll().toString());
        f.close();
    }
}
