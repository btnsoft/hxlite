class Main {
    static function main() {
        try (null)() catch (e:Dynamic) Sys.println(e);
        try (null:Dynamic)(1) catch (e:Dynamic) Sys.println(e);
    }
}
