class Main {
    static function main() {
        trace(Type.getInstanceFields(IntIterator), Type.getInstanceFields(List));
        trace(Type.getClassFields(DateTools));
    }
}
