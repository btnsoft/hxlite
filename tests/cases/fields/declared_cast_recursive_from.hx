typedef Node = { ?next:Node, value:Int }
abstract Wrapped({ ?next:Wrapped, value:Int }) from Node to Node {}
class Main {
    static function main() {
        var chain = (({ value:11, next:{ value:42 } }:Node):Wrapped);
        var source:Node = chain;
        Sys.println(source.next.value);
    }
}
