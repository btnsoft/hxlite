class Main {
    static function take(e) {
        var old:Int = e.count;
        var copy:{count:Int} = e;
        copy.count = old + 2;
        Sys.println(e.count);
    }
    static function main() take({count:40});
}
