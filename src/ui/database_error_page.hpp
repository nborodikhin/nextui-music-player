#ifndef __UI_DATABASE_ERROR_PAGE_HPP__
#define __UI_DATABASE_ERROR_PAGE_HPP__

#include <memory>
#include <variant>

#include "db.h"
#include "ui/page/ui_page.hpp"

/**
 * Tells the user that the app cannot open its database. When the database file exists, the page
 * offers to delete it. A confirmed delete requests a restart of the app and closes the page.
 */
class DatabaseErrorPage final : public UiPage {
public:
    using Result = std::monostate;
    /** Pass the failure that `Db_init()` filled. */
    explicit DatabaseErrorPage(const DbInitFailure& failure) : failure(failure) {}
    std::unique_ptr<UiPageImplBase> createPageImpl() const override;

private:
    DbInitFailure failure;
};

#endif
