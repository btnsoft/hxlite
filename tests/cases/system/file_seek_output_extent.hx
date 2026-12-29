import sys.io.*;
class Main {
    static function main() {
        var path = "extent.txt";
        for (flush in [false, true]) {
            File.saveContent(path, "abcdef");
            var o = File.update(path);
            o.seek(5, SeekBegin);
            o.writeString("XYZ");
            if (flush) o.flush();
            o.seek(-1, SeekEnd);
            o.writeString("Q");
            var at = o.tell();
            o.close();
            Sys.println(at + " " + File.getContent(path));
        }
        sys.FileSystem.deleteFile(path);
    }
}
