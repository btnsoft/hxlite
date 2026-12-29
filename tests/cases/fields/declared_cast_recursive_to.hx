typedef Node = { ?next:Node }
abstract Wrapped({ ?next:Wrapped }) to Node {}
class Main {
    static function main() {
        var chain:Wrapped = cast { next:{} };
        var source:Node = chain;
        Sys.println(source.next != null);
    }
}
