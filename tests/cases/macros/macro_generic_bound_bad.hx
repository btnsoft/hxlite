@:genericBuild(M.build()) class Box<A:Bool> {}
class Main {
    static function main() {
        var x:Box<String> = 3;
        Sys.println(x);
    }
}
