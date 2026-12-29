class Main {
    static function main() {
        var a = null;
        var b = switch (a) {};
        Sys.println(b);
    }
}
