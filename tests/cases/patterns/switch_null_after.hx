class Main {
    static function next(x:Null<Int>):Int {
        switch x { case null: return 1; }
        return x + 1;
    }
    static function label(x:String):String {
        switch x { case null: return "empty"; default: return x; }
    }
    static function main() {
        Sys.println(next(null) + next(40));
        Sys.println(label(null) + "/" + label("value"));
        var s = switch (null) { case null: "matched"; };
        Sys.println(s);
    }
}
