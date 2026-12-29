class Main {
    static function main() {
        var x = 4;
        {
            var x = 7;
            Sys.println(x);
        }
        Sys.println(x);
    }
}
