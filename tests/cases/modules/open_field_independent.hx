class Main {
    static function send(e:{id:Int, label:String}) e.id++;
    static function take(e) {
        var old:Int = e.id;
        send(e);
        e.label = "value";
        Sys.println(e.label + e.id);
    }
    static function main() {
        take({id:41, label:"old"});
        var second = {id:5, label:"next"};
        send(second);
        Sys.println(second.id);
    }
}
