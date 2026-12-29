typedef Node = { ?next:Node, value:Int }
abstract Wrapped({ ?next:Wrapped, value:String }) from Node to Node {}
class Main {
    static function main() {
        ((null:Node):Wrapped);
    }
}
