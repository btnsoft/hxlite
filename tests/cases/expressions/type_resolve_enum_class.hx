enum Choice { Yes; No; }
class Main {
    static function main() {
        var x:Dynamic = 1;
        Sys.println(Type.createEmptyInstance(x));
        Sys.println(Type.resolveClass("Choice"));
        Sys.println(Type.resolveEnum("Main"));
        Sys.println(Choice.Yes);
    }
}
