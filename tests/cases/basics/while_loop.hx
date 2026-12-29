class Main {
    static function main() {
        var n = 4;
        var sum = 0;
        while (n > 0) {
            sum = sum + n;
            n = n - 1;
        }
        Sys.println(sum);
    }
}
