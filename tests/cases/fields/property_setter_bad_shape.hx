class Main {
    static var item(default,set):{a:Int};
    static function set_item(v:{a:Int, ?b:Int}):{a:Int} return v;
    static function main() item = {a:1, b:2};
}
