class Box {
    public function new(k:String) {
        switch k {
            case "skip": return;
        }
        Sys.println(k);
    }
}
class Main {
    static function main() {
        var box = inline new Box("go");
    }
}
