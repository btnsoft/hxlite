class Main {
    static function take(e) {
        var old:Int = e.count;
        e = {count:3};
        e.count = 4;
    }
    static function main() take({count:1});
}
