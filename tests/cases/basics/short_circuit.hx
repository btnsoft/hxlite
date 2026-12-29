class Main {
    static function main() {
        var x = 1;
        var flag = false && ((x = 9) > 0);
        Sys.println(x);
        Sys.println(flag);
    }
}
