#include "vfy/integration/token_bridge.hpp"
#include "Lexer.hpp"

namespace vfy {
namespace {

// Keep the bridge explicit about the ordering dependency on both enums.
#define SAME_TOKEN(name) static_assert(static_cast<int>(TokenType::name) == \
                                       static_cast<int>(::TokenType::name))
SAME_TOKEN(KW_FUNCTION);
SAME_TOKEN(KW_REQUIRES);
SAME_TOKEN(KW_ENSURES);
SAME_TOKEN(KW_VAR);
SAME_TOKEN(KW_RETURN);
SAME_TOKEN(KW_IF);
SAME_TOKEN(KW_ELSE);
SAME_TOKEN(KW_WHILE);
SAME_TOKEN(KW_INVARIANT);
SAME_TOKEN(KW_ASSERT);
SAME_TOKEN(KW_ASSUME);
SAME_TOKEN(KW_FORALL);
SAME_TOKEN(KW_TRUE);
SAME_TOKEN(KW_FALSE);
SAME_TOKEN(KW_RESULT);
SAME_TOKEN(TYPE_INT);
SAME_TOKEN(TYPE_RAT);
SAME_TOKEN(TYPE_POLY);
SAME_TOKEN(IDENTIFIER);
SAME_TOKEN(INTEGER_LITERAL);
SAME_TOKEN(BUILTIN_ABS);
SAME_TOKEN(BUILTIN_NUM);
SAME_TOKEN(BUILTIN_DEN);
SAME_TOKEN(BUILTIN_ZERO_POLY);
SAME_TOKEN(BUILTIN_SIZE);
SAME_TOKEN(BUILTIN_COEFF);
SAME_TOKEN(BUILTIN_SET_COEFF);
SAME_TOKEN(OP_PLUS);
SAME_TOKEN(OP_MINUS);
SAME_TOKEN(OP_MULTIPLY);
SAME_TOKEN(OP_DIVIDE);
SAME_TOKEN(OP_INT_DIVIDE);
SAME_TOKEN(OP_MODULO);
SAME_TOKEN(OP_EQUAL);
SAME_TOKEN(OP_NOT_EQUAL);
SAME_TOKEN(OP_LESS);
SAME_TOKEN(OP_LESS_EQUAL);
SAME_TOKEN(OP_GREATER);
SAME_TOKEN(OP_GREATER_EQUAL);
SAME_TOKEN(OP_AND);
SAME_TOKEN(OP_OR);
SAME_TOKEN(OP_NOT);
SAME_TOKEN(ASSIGN);
SAME_TOKEN(ARROW);
SAME_TOKEN(LEFT_PAREN);
SAME_TOKEN(RIGHT_PAREN);
SAME_TOKEN(LEFT_BRACE);
SAME_TOKEN(RIGHT_BRACE);
SAME_TOKEN(LEFT_BRACKET);
SAME_TOKEN(RIGHT_BRACKET);
SAME_TOKEN(COMMA);
SAME_TOKEN(COLON);
SAME_TOKEN(SEMICOLON);
SAME_TOKEN(DOT);
SAME_TOKEN(END_OF_FILE);
#undef SAME_TOKEN

} // namespace

std::vector<Token> tokenize(const std::string& source)
{
    try {
        auto original = Lexer(source).tokenize();
        std::vector<Token> result;
        result.reserve(original.size());
        for (auto& token : original) {
            result.push_back({static_cast<TokenType>(token.type), std::move(token.lexeme),
                              {token.location.line, token.location.column}});
        }
        return result;
    } catch (const LexicalError& error) {
        throw LexingError(error.what(), {error.location.line, error.location.column});
    }
}

} // namespace vfy
