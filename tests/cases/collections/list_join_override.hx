class CustomList extends List<Int> {
    public function new() {
        super();
        add(1);
        add(2);
    }

    public override function join(sep:String) return "custom";
}
class Main {
    static function main() {
        var items = new CustomList();
        Sys.println(items.join("|"));
        Sys.println(items.toString());
    }
}
