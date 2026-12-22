#include "sentinel/ai/behavior.hpp"

#include <gtest/gtest.h>

namespace {
using namespace sentinel::ai;
struct Board {
    bool alert{};
    int scans{}, moves{}, aborts{};
    std::string log;
};
using Tree=Behavior<Board>;

TEST(Behavior, ReactivePriorityPreemptsBeforeAcquiringNewResources) {
    Tree tree(Tree::selector("root",{
        Tree::sequence("danger",{
            Tree::condition("alert",[](const Board& b){return b.alert;}),
            Tree::action("chase",[](Board& b){b.log+="chase "; return Status::running;})
        }),
        Tree::action("walk",[](Board& b){b.log+="walk "; return Status::running;},
            [](Board& b){b.log+="abort "; ++b.aborts;})
    }));
    Tree::Execution state;
    Board board;
    EXPECT_EQ(state.status(0),Status::idle);
    EXPECT_EQ(tree.tick(state,board),Status::running);
    EXPECT_EQ(state.status(1),Status::failure);
    EXPECT_EQ(state.status(3),Status::idle);
    EXPECT_EQ(state.status(4),Status::running);
    board.alert=true;
    tree.tick(state,board);
    tree.tick(state,board);
    EXPECT_EQ(board.log,"walk abort chase chase ");
    EXPECT_EQ(state.status(4),Status::idle);
    EXPECT_EQ(state.status(2),Status::success);
    EXPECT_EQ(board.aborts,1);
    EXPECT_EQ(state.interruptions(),1u);
}

TEST(Behavior, SequenceResumesPerAgentAndResetsAfterCompletion) {
    Tree tree(Tree::sequence("path",{
        Tree::action("plan",[](Board& b){++b.scans; return Status::success;}),
        Tree::action("move",[](Board& b){return ++b.moves%2?Status::running:Status::success;})
    },true));
    Tree::Execution first,second;
    Board a,b;
    EXPECT_EQ(tree.tick(first,a),Status::running);
    EXPECT_EQ(tree.tick(second,b),Status::running);
    EXPECT_EQ(tree.tick(first,a),Status::success);
    EXPECT_EQ(first.status(1),Status::idle);
    EXPECT_EQ(second.status(1),Status::success);
    EXPECT_EQ(a.scans,1);
    EXPECT_EQ(b.moves,1);
    tree.tick(first,a);
    EXPECT_EQ(a.scans,2);
    EXPECT_EQ(first.interruptions(),0u);
}

TEST(Behavior, InterruptedResumableBranchRestartsAtFirstChild) {
    Tree tree(Tree::selector("root",{
        Tree::condition("stop",[](const Board& b){return b.alert;}),
        Tree::sequence("resume",{
            Tree::action("sense",[](Board& b){++b.scans;return Status::success;}),
            Tree::action("move",[](Board&){return Status::running;},[](Board& b){++b.aborts;})
        },true)
    }));
    Tree::Execution state;
    Board b;
    tree.tick(state,b);
    b.alert=true;
    EXPECT_EQ(tree.tick(state,b),Status::success);
    b.alert=false;
    tree.tick(state,b);
    EXPECT_EQ(b.scans,2);
    tree.halt(state,b);
    tree.halt(state,b);
    EXPECT_EQ(b.aborts,2);
    EXPECT_EQ(state.status(0),Status::idle);
}

TEST(Behavior, InverterPreservesRunningAndPropagatesFailure) {
    Tree tree(Tree::invert("not",Tree::action("check",[](Board& b){
        return ++b.scans==1?Status::running:(b.alert?Status::success:Status::failure);
    })));
    Tree::Execution state;
    Board b;
    EXPECT_EQ(tree.tick(state,b),Status::running);
    EXPECT_EQ(tree.tick(state,b),Status::success);
    b.alert=true;
    EXPECT_EQ(tree.tick(state,b),Status::failure);
}

TEST(Behavior, RejectsMalformedNodesInvalidResultsAndWrongOwners) {
    EXPECT_THROW((void)Tree(Tree::selector("empty",{})),std::invalid_argument);
    EXPECT_THROW((void)Tree(Tree::action("missing",{})),std::invalid_argument);
    Tree invalid(Tree::action("invalid",[](Board&){return Status::idle;}));
    Tree valid(Tree::condition("always",[](const Board&){return true;}));
    Tree::Execution state;
    Board b;
    EXPECT_THROW(invalid.tick(state,b),std::logic_error);
    EXPECT_THROW(valid.tick(state,b),std::logic_error);
    invalid.halt(state,b);
    EXPECT_EQ(valid.tick(state,b),Status::success);
}
} // namespace
