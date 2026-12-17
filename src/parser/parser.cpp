// Из модуля Маришкин.
#include "vfy/parser/parser.hpp"

#include <sstream>
#include <utility>

namespace vfy::parser {
namespace {

using namespace ast;

SourceLocation endOf(const Token& token) {
    SourceLocation end = token.location;
    end.column += token.lexeme.size();
    return end;
}

std::string expectedName(TokenType type) {
    return tokenTypeName(type);
}

ExpressionPtr makeExpression(ExpressionNode node, SourceSpan span) {
    return std::make_shared<Expression>(Expression{std::move(node), span});
}

Formula makeFormula(FormulaNode node, SourceSpan span) {
    return Formula{std::move(node), span};
}

} // namespace

Parser::ParseFailure::ParseFailure(ParseError parseError)
    : std::runtime_error(parseError.message), error(std::move(parseError)) {}

Parser::Parser(const std::vector<Token>& tokens) : tokens_(tokens) {}

ParseResult Parser::parse() {
    position_ = 0;

    // END_OF_FILE is part of the Lexer -> Parser contract, not an implicit token.
    if (tokens_.empty() || tokens_.back().type != TokenType::END_OF_FILE) {
        const Token& last = tokens_.empty() ? current() : tokens_.back();
        const SourceLocation location = tokens_.empty() ? last.location : endOf(last);
        ParseError error{location,
                        last.type,
                        "Последовательность токенов должна завершаться END_OF_FILE.",
                        {TokenType::END_OF_FILE}};
        return ParseResult{std::nullopt, {std::move(error)}};
    }

    try {
        ast::Program program = parseProgram();
        return ParseResult{std::move(program), {}};
    } catch (const ParseFailure& failure) {
        return ParseResult{std::nullopt, {failure.error}};
    }
}

const Token& Parser::current() const {
    static const Token eof{TokenType::END_OF_FILE, "", SourceLocation{1, 1}};
    if (tokens_.empty() || position_ >= tokens_.size()) {
        return eof;
    }
    return tokens_[position_];
}

const Token& Parser::previous() const {
    static const Token eof{TokenType::END_OF_FILE, "", SourceLocation{1, 1}};
    if (tokens_.empty() || position_ == 0) {
        return eof;
    }
    return tokens_[position_ - 1];
}

bool Parser::at(TokenType type) const {
    return current().type == type;
}

bool Parser::match(TokenType type) {
    if (!at(type)) {
        return false;
    }
    if (position_ < tokens_.size()) {
        ++position_;
    }
    return true;
}

const Token& Parser::expect(TokenType type, const std::string& description) {
    if (at(type)) {
        const Token& token = current();
        if (position_ < tokens_.size()) {
            ++position_;
        }
        return token;
    }

    std::string wanted = description.empty() ? expectedName(type) : description;
    std::ostringstream message;
    message << "Ожидалось " << wanted << ", но обнаружен "
            << tokenTypeName(current().type);
    if (!current().lexeme.empty()) {
        message << " ('" << current().lexeme << "')";
    }
    fail(message.str(), {type});
}

[[noreturn]] void Parser::fail(const std::string& message,
                                std::vector<TokenType> expected) {
    throw ParseFailure(ParseError{current().location, current().type, message,
                                std::move(expected)});
}

SourceSpan Parser::spanFrom(const SourceLocation& begin, const Token& last) const {
    return SourceSpan{begin, endOf(last)};
}

SourceSpan Parser::spanFrom(const SourceLocation& begin, const SourceSpan& last) const {
    return SourceSpan{begin, last.end};
}

ast::Program Parser::parseProgram() {
    const Token& functionToken = expect(TokenType::KW_FUNCTION, "ключевое слово function");
    const SourceLocation begin = functionToken.location;

    const Token& name = expect(TokenType::IDENTIFIER, "имя функции");
    ast::Program program;
    program.name = name.lexeme;

    expect(TokenType::LEFT_PAREN, "'('");
    if (!at(TokenType::RIGHT_PAREN)) {
        program.parameters.push_back(parseParameter());
        while (match(TokenType::COMMA)) {
            program.parameters.push_back(parseParameter());
        }
    }
    expect(TokenType::RIGHT_PAREN, "')'");
    expect(TokenType::ARROW, "'->' перед возвращаемым типом");
    program.return_type = parseType();

    expect(TokenType::KW_REQUIRES, "обязательная аннотация requires");
    program.requires_formula = parseFormula();
    expect(TokenType::SEMICOLON, "';' после requires");

    expect(TokenType::KW_ENSURES, "обязательная аннотация ensures");
    program.ensures = parseFormula();
    expect(TokenType::SEMICOLON, "';' после ensures");

    expect(TokenType::LEFT_BRACE, "'{' в начале тела функции");

    // Local variables are legal only before the first executable statement.
    while (at(TokenType::KW_VAR)) {
        program.local_variables.push_back(parseVariableDeclaration());
    }

    while (!at(TokenType::KW_RETURN) && !at(TokenType::RIGHT_BRACE) &&
        !at(TokenType::END_OF_FILE)) {
        program.statements.push_back(parseStatement());
    }

    program.return_statement = parseReturnStatement();
    const Token& closingBrace = expect(TokenType::RIGHT_BRACE, "'}' после return");
    expect(TokenType::END_OF_FILE, "END_OF_FILE после единственной функции");
    program.span = spanFrom(begin, closingBrace);
    return program;
}

ast::Type Parser::parseType() {
    const Token token = current();
    if (match(TokenType::TYPE_INT)) {
        return Type{TypeKind::Int, {}, spanFrom(token.location, previous())};
    }
    if (match(TokenType::TYPE_RAT)) {
        return Type{TypeKind::Rat, {}, spanFrom(token.location, previous())};
    }
    if (match(TokenType::TYPE_POLY)) {
        expect(TokenType::LEFT_BRACKET, "'[' после poly");
        const Token& degree = expect(TokenType::INTEGER_LITERAL, "целочисленный литерал степени poly[N]");
        expect(TokenType::RIGHT_BRACKET, "']' после степени многочлена");
        return Type{TypeKind::Poly, degree.lexeme, spanFrom(token.location, previous())};
    }
    fail("Ожидался тип int, rat или poly[N].",
        {TokenType::TYPE_INT, TokenType::TYPE_RAT, TokenType::TYPE_POLY});
}

ast::Parameter Parser::parseParameter() {
    const Token& name = expect(TokenType::IDENTIFIER, "имя параметра");
    expect(TokenType::COLON, "':' после имени параметра");
    Type type = parseType();
    return Parameter{name.lexeme, type, spanFrom(name.location, type.span)};
}

ast::VariableDeclaration Parser::parseVariableDeclaration() {
    const Token& start = expect(TokenType::KW_VAR);
    const Token& name = expect(TokenType::IDENTIFIER, "имя локальной переменной");
    expect(TokenType::COLON, "':' после имени локальной переменной");
    Type type = parseType();
    expect(TokenType::ASSIGN, "':=' в объявлении локальной переменной");
    ExpressionPtr initializer = parseExpression();
    const Token& semicolon = expect(TokenType::SEMICOLON, "';' после объявления переменной");
    return VariableDeclaration{name.lexeme, type, std::move(initializer),
                                spanFrom(start.location, semicolon)};
}

ast::ReturnStatement Parser::parseReturnStatement() {
    const Token& start = expect(TokenType::KW_RETURN, "единственный финальный return");
    ExpressionPtr value = parseExpression();
    const Token& semicolon = expect(TokenType::SEMICOLON, "';' после return");
    return ReturnStatement{std::move(value), spanFrom(start.location, semicolon)};
}

ast::Block Parser::parseBlock() {
    const Token& opening = expect(TokenType::LEFT_BRACE, "'{' в начале блока");
    Block block;
    while (!at(TokenType::RIGHT_BRACE) && !at(TokenType::END_OF_FILE)) {
        if (at(TokenType::KW_VAR)) {
            fail("Объявления var разрешены только в начале внешнего тела функции.");
        }
        if (at(TokenType::KW_RETURN)) {
            fail("return запрещён во вложенных блоках; он должен быть последней командой функции.");
        }
        block.statements.push_back(parseStatement());
    }
    const Token& closing = expect(TokenType::RIGHT_BRACE, "'}' в конце блока");
    block.span = spanFrom(opening.location, closing);
    return block;
}

ast::StatementPtr Parser::parseStatement() {
    if (at(TokenType::IDENTIFIER)) return parseAssignment();
    if (at(TokenType::KW_IF)) return parseIfStatement();
    if (at(TokenType::KW_WHILE)) return parseWhileStatement();
    if (at(TokenType::KW_ASSERT)) return parseAssertStatement();
    if (at(TokenType::KW_ASSUME)) return parseAssumeStatement();
    if (at(TokenType::KW_VAR)) {
        fail("Объявления var должны находиться в начале внешнего тела функции.");
    }
    if (at(TokenType::KW_RETURN)) {
        fail("return допускается только один раз и только в конце внешнего тела функции.");
    }
    fail("Ожидалась команда: присваивание, if, while, assert или assume.",
        {TokenType::IDENTIFIER, TokenType::KW_IF, TokenType::KW_WHILE,
        TokenType::KW_ASSERT, TokenType::KW_ASSUME});
}

ast::StatementPtr Parser::parseAssignment() {
    const Token& targetToken = expect(TokenType::IDENTIFIER, "имя переменной слева от :=");
    if (at(TokenType::LEFT_PAREN)) {
        fail("Вызовы пользовательских функций не поддерживаются; ожидалось присваивание.");
    }
    expect(TokenType::ASSIGN, "':=' в присваивании");
    ExpressionPtr value = parseExpression();
    const Token& semicolon = expect(TokenType::SEMICOLON, "';' после присваивания");
    VariableReference target{targetToken.lexeme, spanFrom(targetToken.location, targetToken)};
    return std::make_shared<Statement>(Statement{
        Assignment{std::move(target), std::move(value)},
        spanFrom(targetToken.location, semicolon)});
}

ast::StatementPtr Parser::parseIfStatement() {
    const Token& start = expect(TokenType::KW_IF);
    expect(TokenType::LEFT_PAREN, "'(' после if");
    Formula condition = parseFormula();
    expect(TokenType::RIGHT_PAREN, "')' после условия if");
    Block thenBlock = parseBlock();
    expect(TokenType::KW_ELSE, "обязательная ветвь else после then-блока");
    Block elseBlock = parseBlock();
    SourceSpan span = spanFrom(start.location, elseBlock.span);
    return std::make_shared<Statement>(Statement{
        IfStatement{std::move(condition), std::move(thenBlock), std::move(elseBlock)}, span});
}

ast::StatementPtr Parser::parseWhileStatement() {
    const Token& start = expect(TokenType::KW_WHILE);
    expect(TokenType::LEFT_PAREN, "'(' после while");
    Formula condition = parseFormula();
    expect(TokenType::RIGHT_PAREN, "')' после условия while");
    expect(TokenType::KW_INVARIANT, "обязательный invariant после условия while");
    Formula invariant = parseFormula();
    expect(TokenType::SEMICOLON, "';' после invariant");
    Block body = parseBlock();
    SourceSpan span = spanFrom(start.location, body.span);
    return std::make_shared<Statement>(Statement{
        WhileStatement{std::move(condition), std::move(invariant), std::move(body)}, span});
}

ast::StatementPtr Parser::parseAssertStatement() {
    const Token& start = expect(TokenType::KW_ASSERT);
    Formula condition = parseFormula();
    const Token& semicolon = expect(TokenType::SEMICOLON, "';' после assert");
    return std::make_shared<Statement>(Statement{
        AssertStatement{std::move(condition)}, spanFrom(start.location, semicolon)});
}

ast::StatementPtr Parser::parseAssumeStatement() {
    const Token& start = expect(TokenType::KW_ASSUME);
    Formula condition = parseFormula();
    const Token& semicolon = expect(TokenType::SEMICOLON, "';' после assume");
    return std::make_shared<Statement>(Statement{
        AssumeStatement{std::move(condition)}, spanFrom(start.location, semicolon)});
}

ast::Formula Parser::parseFormula() {
    return parseImplication();
}

ast::Formula Parser::parseImplication() {
    Formula left = parseDisjunction();
    if (match(TokenType::ARROW)) {
        Formula right = parseImplication(); // implication is right-associative
        SourceSpan span = spanFrom(left.span.begin, right.span);
        return makeFormula(ImpliesFormula{
            std::make_shared<Formula>(std::move(left)),
            std::make_shared<Formula>(std::move(right))}, span);
    }
    return left;
}

ast::Formula Parser::parseDisjunction() {
    Formula left = parseConjunction();
    while (match(TokenType::OP_OR)) {
        Formula right = parseConjunction();
        SourceSpan span = spanFrom(left.span.begin, right.span);
        left = makeFormula(OrFormula{
            std::make_shared<Formula>(std::move(left)),
            std::make_shared<Formula>(std::move(right))}, span);
    }
    return left;
}

ast::Formula Parser::parseConjunction() {
    Formula left = parseFormulaUnary();
    while (match(TokenType::OP_AND)) {
        Formula right = parseFormulaUnary();
        SourceSpan span = spanFrom(left.span.begin, right.span);
        left = makeFormula(AndFormula{
            std::make_shared<Formula>(std::move(left)),
            std::make_shared<Formula>(std::move(right))}, span);
    }
    return left;
}

ast::Formula Parser::parseFormulaUnary() {
    if (match(TokenType::OP_NOT)) {
        const SourceLocation begin = previous().location;
        Formula operand = parseFormulaUnary();
        SourceSpan span = spanFrom(begin, operand.span);
        return makeFormula(NotFormula{std::make_shared<Formula>(std::move(operand))}, span);
    }
    if (at(TokenType::KW_FORALL)) {
        const Token& start = expect(TokenType::KW_FORALL);
        expect(TokenType::LEFT_PAREN, "'(' после forall");
        const Token& variable = expect(TokenType::IDENTIFIER, "имя переменной квантора forall");
        expect(TokenType::COLON, "':' после переменной квантора");
        expect(TokenType::TYPE_INT, "тип int у переменной forall");
        expect(TokenType::RIGHT_PAREN, "')' после объявления переменной forall");
        expect(TokenType::DOT, "'.' между объявлением forall и формулой");
        Formula body = parseFormula();
        SourceSpan span = spanFrom(start.location, body.span);
        return makeFormula(ForAllFormula{variable.lexeme,
                                        std::make_shared<Formula>(std::move(body))}, span);
    }
    return parseFormulaAtom();
}

ast::Formula Parser::parseFormulaAtom() {
    if (match(TokenType::KW_TRUE)) {
        return makeFormula(BooleanLiteral{true}, spanFrom(previous().location, previous()));
    }
    if (match(TokenType::KW_FALSE)) {
        return makeFormula(BooleanLiteral{false}, spanFrom(previous().location, previous()));
    }

    if (at(TokenType::LEFT_PAREN)) {
        // '(' may start either a parenthesized formula or a parenthesized arithmetic
        // expression used on the left side of a comparison. Try the formula form first.
        const std::size_t savedPosition = position_;
        const SourceLocation begin = current().location;
        try {
            expect(TokenType::LEFT_PAREN);
            Formula nested = parseFormula();
            const Token& closing = expect(TokenType::RIGHT_PAREN, "')' после формулы");
            nested.span = spanFrom(begin, closing);
            return nested;
        } catch (const ParseFailure&) {
            position_ = savedPosition;
        }
    }

    return parseComparison();
}

ast::Formula Parser::parseComparison() {
    ExpressionPtr left = parseExpression();
    if (!isComparisonOperator(current().type)) {
        fail("Ожидался оператор сравнения между арифметическими выражениями.",
            {TokenType::OP_EQUAL, TokenType::OP_NOT_EQUAL, TokenType::OP_LESS,
            TokenType::OP_LESS_EQUAL, TokenType::OP_GREATER, TokenType::OP_GREATER_EQUAL});
    }
    ComparisonOperator op = parseComparisonOperator();
    ExpressionPtr right = parseExpression();
    if (isComparisonOperator(current().type)) {
        fail("Цепочки сравнений не поддерживаются; объединяйте сравнения через &&.");
    }
    const SourceSpan comparisonSpan = spanFrom(left->span.begin, right->span);
    return makeFormula(Comparison{std::move(left), op, std::move(right)}, comparisonSpan);
}

bool Parser::isComparisonOperator(TokenType type) const {
    switch (type) {
        case TokenType::OP_EQUAL:
        case TokenType::OP_NOT_EQUAL:
        case TokenType::OP_LESS:
        case TokenType::OP_LESS_EQUAL:
        case TokenType::OP_GREATER:
        case TokenType::OP_GREATER_EQUAL:
            return true;
        default:
            return false;
    }
}

ast::ComparisonOperator Parser::parseComparisonOperator() {
    switch (current().type) {
        case TokenType::OP_EQUAL: match(TokenType::OP_EQUAL); return ComparisonOperator::Equal;
        case TokenType::OP_NOT_EQUAL: match(TokenType::OP_NOT_EQUAL); return ComparisonOperator::NotEqual;
        case TokenType::OP_LESS: match(TokenType::OP_LESS); return ComparisonOperator::Less;
        case TokenType::OP_LESS_EQUAL: match(TokenType::OP_LESS_EQUAL); return ComparisonOperator::LessEqual;
        case TokenType::OP_GREATER: match(TokenType::OP_GREATER); return ComparisonOperator::Greater;
        case TokenType::OP_GREATER_EQUAL: match(TokenType::OP_GREATER_EQUAL); return ComparisonOperator::GreaterEqual;
        default:
            fail("Ожидался оператор сравнения.",
                {TokenType::OP_EQUAL, TokenType::OP_NOT_EQUAL, TokenType::OP_LESS,
                TokenType::OP_LESS_EQUAL, TokenType::OP_GREATER, TokenType::OP_GREATER_EQUAL});
    }
}

ast::ExpressionPtr Parser::parseExpression() {
    return parseAdditiveExpression();
}

ast::ExpressionPtr Parser::parseAdditiveExpression() {
    ExpressionPtr left = parseMultiplicativeExpression();
    while (at(TokenType::OP_PLUS) || at(TokenType::OP_MINUS)) {
        const TokenType opToken = current().type;
        match(opToken);
        ExpressionPtr right = parseMultiplicativeExpression();
        const SourceSpan span = spanFrom(left->span.begin, right->span);
        const BinaryOperator op = opToken == TokenType::OP_PLUS
                                    ? BinaryOperator::Add : BinaryOperator::Subtract;
        left = makeExpression(BinaryExpression{op, std::move(left), std::move(right)}, span);
    }
    return left;
}

ast::ExpressionPtr Parser::parseMultiplicativeExpression() {
    ExpressionPtr left = parseUnaryExpression();
    while (at(TokenType::OP_MULTIPLY) || at(TokenType::OP_DIVIDE) ||
        at(TokenType::OP_INT_DIVIDE) || at(TokenType::OP_MODULO)) {
        const TokenType opToken = current().type;
        match(opToken);
        ExpressionPtr right = parseUnaryExpression();
        const SourceSpan span = spanFrom(left->span.begin, right->span);
        BinaryOperator op = BinaryOperator::Multiply;
        switch (opToken) {
            case TokenType::OP_DIVIDE: op = BinaryOperator::Divide; break;
            case TokenType::OP_INT_DIVIDE: op = BinaryOperator::IntegerDivide; break;
            case TokenType::OP_MODULO: op = BinaryOperator::Modulo; break;
            default: break;
        }
        left = makeExpression(BinaryExpression{op, std::move(left), std::move(right)}, span);
    }
    return left;
}

ast::ExpressionPtr Parser::parseUnaryExpression() {
    if (at(TokenType::OP_PLUS) || at(TokenType::OP_MINUS)) {
        const Token token = current();
        match(token.type);
        ExpressionPtr operand = parseUnaryExpression();
        const UnaryOperator op = token.type == TokenType::OP_PLUS
                                    ? UnaryOperator::Plus : UnaryOperator::Minus;
        const SourceSpan unarySpan = spanFrom(token.location, previous());
        return makeExpression(UnaryExpression{op, std::move(operand)}, unarySpan);
    }
    return parsePrimaryExpression();
}

ast::ExpressionPtr Parser::parsePrimaryExpression() {
    if (match(TokenType::INTEGER_LITERAL)) {
        const Token& token = previous();
        return makeExpression(IntegerLiteral{token.lexeme}, spanFrom(token.location, token));
    }
    if (match(TokenType::IDENTIFIER)) {
        const Token& token = previous();
        if (at(TokenType::LEFT_PAREN)) {
            fail("Вызовы пользовательских функций не поддерживаются; допускаются только встроенные вызовы.");
        }
        return makeExpression(VariableReference{token.lexeme, spanFrom(token.location, token)},
                            spanFrom(token.location, token));
    }
    if (match(TokenType::KW_RESULT)) {
        const Token& token = previous();
        return makeExpression(ResultReference{}, spanFrom(token.location, token));
    }
    if (at(TokenType::BUILTIN_ABS) || at(TokenType::BUILTIN_NUM) ||
        at(TokenType::BUILTIN_DEN) || at(TokenType::BUILTIN_ZERO_POLY) ||
        at(TokenType::BUILTIN_SIZE) || at(TokenType::BUILTIN_COEFF) ||
        at(TokenType::BUILTIN_SET_COEFF)) {
        return parseBuiltinCall();
    }
    if (match(TokenType::TYPE_RAT)) {
        const Token& token = previous();
        expect(TokenType::LEFT_PAREN, "'(' после rat в конструкторе");
        ExpressionPtr numerator = parseExpression();
        expect(TokenType::COMMA, "',' между аргументами rat");
        ExpressionPtr denominator = parseExpression();
        const Token& closing = expect(TokenType::RIGHT_PAREN, "')' после аргументов rat");
        return makeExpression(RatConstructor{std::move(numerator), std::move(denominator)},
                            spanFrom(token.location, closing));
    }
    if (match(TokenType::LEFT_PAREN)) {
        const Token& opening = previous();
        ExpressionPtr inner = parseExpression();
        const Token& closing = expect(TokenType::RIGHT_PAREN, "')' после арифметического выражения");
        inner->span = spanFrom(opening.location, closing);
        return inner;
    }
    fail("Ожидалось арифметическое выражение: литерал, имя, result, встроенный вызов или '(' expression ')'.",
        {TokenType::INTEGER_LITERAL, TokenType::IDENTIFIER, TokenType::KW_RESULT,
        TokenType::LEFT_PAREN, TokenType::BUILTIN_ABS, TokenType::BUILTIN_NUM,
        TokenType::BUILTIN_DEN, TokenType::BUILTIN_ZERO_POLY, TokenType::BUILTIN_SIZE,
        TokenType::BUILTIN_COEFF, TokenType::BUILTIN_SET_COEFF, TokenType::TYPE_RAT});
}

ast::ExpressionPtr Parser::parseBuiltinCall() {
    const Token token = current();
    match(token.type);
    expect(TokenType::LEFT_PAREN, "'(' после имени встроенной операции");

    BuiltinFunction function = BuiltinFunction::Abs;
    std::size_t arity = 1;
    switch (token.type) {
        case TokenType::BUILTIN_ABS: function = BuiltinFunction::Abs; arity = 1; break;
        case TokenType::BUILTIN_NUM: function = BuiltinFunction::Num; arity = 1; break;
        case TokenType::BUILTIN_DEN: function = BuiltinFunction::Den; arity = 1; break;
        case TokenType::BUILTIN_ZERO_POLY: function = BuiltinFunction::ZeroPoly; arity = 1; break;
        case TokenType::BUILTIN_SIZE: function = BuiltinFunction::Size; arity = 1; break;
        case TokenType::BUILTIN_COEFF: function = BuiltinFunction::Coeff; arity = 2; break;
        case TokenType::BUILTIN_SET_COEFF: function = BuiltinFunction::SetCoeff; arity = 3; break;
        default: break;
    }

    std::vector<ExpressionPtr> arguments;
    arguments.push_back(parseExpression());
    for (std::size_t i = 1; i < arity; ++i) {
        expect(TokenType::COMMA, "',' между аргументами встроенной операции");
        arguments.push_back(parseExpression());
    }
    const Token& closing = expect(TokenType::RIGHT_PAREN, "')' после аргументов встроенной операции");
    return makeExpression(BuiltinCall{function, std::move(arguments)},
                        spanFrom(token.location, closing));
}

} // namespace vfy::parser
