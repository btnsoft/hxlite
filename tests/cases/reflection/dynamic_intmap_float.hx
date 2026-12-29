class Main {
    static function main() {
        var m = [1=>1,2=>2];
        var get:Dynamic=m.get, remove:Dynamic=m.remove, put:Dynamic=m.set;
        Sys.println(get(1.5));
        Sys.println(remove(1.5));
        put(2.75, 7);
        Sys.println(m.get(2));
    }
}
