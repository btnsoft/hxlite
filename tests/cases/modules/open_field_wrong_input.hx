class Main {
    static function send(e:{id:Int}) {}
    static function take(e) {
        var n:Int = e.id;
        send(e);
        Sys.println(n);
    }
    static function main() take({id:"two"});
}
