class Main {
    static function main() {
        var x = 0;
        while (true) {
            x++;
            if (x == 2) continue;
            if (x == 4) break;
            Sys.println(x);
        }
    }
}
