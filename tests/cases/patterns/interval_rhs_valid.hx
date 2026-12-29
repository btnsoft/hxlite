class Main {
    static function main() {
        var start = 2;
        Sys.println([for (n in start...5) n]);
        Sys.println([for (n in 2 ... 4) n]);
        Sys.println([for (n in 1...3) n]);
    }
}
