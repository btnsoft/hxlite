class Item {
    var items:List<Dynamic>;

    public function new(items:List<Dynamic>) this.items = items;

    public function toString() {
        items.add("after");
        return "before";
    }
}
class Main {
    static function main() {
        var items = new List<Dynamic>();
        items.add(new Item(items));
        Sys.println(items.join("|"));
    }
}
