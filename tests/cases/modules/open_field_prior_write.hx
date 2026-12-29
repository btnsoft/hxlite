class Main {
    static function read(e:{var count(default,null):Int;}) return e.count;
    static function take(e) {
        var old:Int = e.count;
        e.count = old + 1;
        var current = read(e);
        e.count = current + 1;
        Sys.println(e.count);
    }
    static function main() take({count:40});
}
