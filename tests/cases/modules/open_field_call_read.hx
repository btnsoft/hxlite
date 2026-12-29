class Main {
    static function send(e:{id:Int}) {}
    static function take(e) {
        var v:Int = e.id;
        send(e);
        e.id = 2;
    }
    static function main() take({id:1});
}
