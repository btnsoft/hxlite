class Main {
    static function main() {
        var items = new List<Int>();
        Sys.println("[" + items.join(null) + "]");
        items.add(1);
        Sys.println(items.join(null));
        items.add(2);
        Sys.println(items.join(null));
        Sys.println(items.join("|"));
        var asDynamic:Dynamic = items;
        Sys.println(asDynamic.join());
        Sys.println(asDynamic.join("-"));
    }
}
