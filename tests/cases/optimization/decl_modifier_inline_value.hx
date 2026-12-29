enum abstract Label(String) {
    var Text = {
        var suffix = "!";
        inline function add(s:String = "hello") return s + suffix;
        add() + add("world");
    };
}
class Main {
    static inline var count = { inline function twice(n:Int) return n + n; twice(3); }
    static function main() {
        Sys.println(Label.Text);
        Sys.println(count);
    }
}
