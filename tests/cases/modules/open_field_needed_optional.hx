class Main {
    static function send(e:{?count:Int}) {}
    static function take(e) {
        var n:Int = e.count;
        send(e);
        Sys.println(n);
    }
    static function main() take({});
}
