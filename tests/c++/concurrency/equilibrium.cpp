#include "ThreadBarrier.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutation++.h>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;
struct Owner
{
    std::unique_ptr<Mutation::Mixture> gas;
    std::vector<double> original, custom;
};
/** Construct independent owners serially, excluding registry/database startup races. */
Owner make_owner(int rank, const std::string &catalog)
{
    const char *mixtures[] = {"air_11", "air_5", "CO2_5", "N2_1"};
    Mutation::MixtureOptions options(catalog == "same" ? "air_11" : mixtures[rank % 4]);
    options.setStateModel("ChemNonEq1T");
    options.setThermodynamicDatabase(catalog == "rrho" ? "RRHO" : "NASA-9");
    Owner owner;
    owner.gas = std::make_unique<Mutation::Mixture>(options);
    auto &gas = *owner.gas;
    owner.original.assign(gas.getDefaultComposition(),
                          gas.getDefaultComposition() + gas.nElements());
    owner.custom.resize(gas.nElements());
    double sum = 0.;
    for (int j = 0; j < gas.nElements(); ++j)
    {
        const auto name = gas.elementName(j);
        owner.custom[j] = name == "e-" ? 0. : name == "O" ? 2. : 3.;
        sum += owner.custom[j];
    }
    for (double &value : owner.custom)
        value /= sum;
    return owner;
}
/** Evaluate equilibrium plus co-located derivatives without any SLIP code or repair. */
std::vector<double> sample(Owner &owner, int rank, int step)
{
    auto &gas = *owner.gas;
    const int index = (rank + step) % 3;
    const double T = 3000. + 1000. * index, p = 1000. * std::pow(10., index);
    auto &inventory = step % 2 ? owner.custom : owner.original;
    gas.equilibrate(T, p, inventory.data());
    std::vector<double> values = {gas.density(),
                                  gas.mixtureEnergyMass(),
                                  gas.mixtureHMass(),
                                  gas.mixtureEquilibriumCpMass(),
                                  gas.mixtureEquilibriumCvMass(),
                                  gas.equilibriumSoundSpeed()};
    const auto ns = gas.nSpecies();
    values.insert(values.end(), gas.X(), gas.X() + ns);
    std::vector<double> derivative(ns);
    gas.dXidT(derivative.data());
    for (double value : derivative)
        values.push_back(value * T);
    gas.dXidP(derivative.data());
    for (double value : derivative)
        values.push_back(value * p);
    return values;
}
} // namespace
/** Run isolated native concurrency checks; nonzero means mismatch, not CFD validation. */
int main(int argc, char **argv)
{
    try
    {
        if (argc != 5)
            throw std::invalid_argument(
                "mode(serial|locked|unlocked) workers rounds catalog(same|mixed|rrho)");
        const std::string mode = argv[1], catalog = argv[4];
        const int count = std::stoi(argv[2]), rounds = std::stoi(argv[3]);
        if (count < 1 || count > 8 || rounds < 1 ||
            (mode != "serial" && mode != "locked" && mode != "unlocked"))
            throw std::invalid_argument("Unsupported probe request");
        std::vector<std::vector<std::vector<double>>> reference(count);
        for (int rank = 0; rank < count; ++rank)
        {
            auto owner = make_owner(rank, catalog);
            for (int i = 0; i < rounds; ++i)
                reference[rank].push_back(sample(owner, rank, i));
        }
        std::uint64_t signature = 14695981039346656037ULL;
        for (const auto &worker : reference)
            for (const auto &sample : worker)
                for (double value : sample)
                {
                    std::uint64_t bits;
                    std::memcpy(&bits, &value, sizeof(bits));
                    for (int byte = 0; byte < 8; ++byte)
                    {
                        signature ^= (bits >> (8 * byte)) & 255;
                        signature *= 1099511628211ULL;
                    }
                }
        std::vector<Owner> owners;
        for (int rank = 0; rank < count; ++rank)
            owners.push_back(make_owner(rank, catalog));
        std::vector<double> worst(count, 0.);
        std::vector<std::exception_ptr> errors(count);
        std::mutex native_mutex;
        ThreadBarrier ready(count);
        std::atomic<int> completed{0};
        /** Check one worker stream against the identical serial native sequence. */
        const auto run = [&](int rank)
        {
            try
            {
                if (mode != "serial")
                    ready.arrive_and_wait();
                for (int i = 0; i < rounds; ++i)
                {
                    std::vector<double> values;
                    if (mode == "locked")
                    {
                        const std::lock_guard<std::mutex> lock(native_mutex);
                        values = sample(owners[rank], rank, i);
                    }
                    else
                        values = sample(owners[rank], rank, i);
                    for (std::size_t j = 0; j < values.size(); ++j)
                    {
                        const double scale =
                            std::max({std::abs(reference[rank][i][j]), std::abs(values[j]), 1.});
                        const double error = std::abs(values[j] - reference[rank][i][j]) / scale;
                        if (!std::isfinite(error))
                            throw std::runtime_error("Nonfinite native equilibrium/derivative");
                        worst[rank] = std::max(worst[rank], error);
                    }
                    ++completed;
                }
            }
            catch (...)
            {
                errors[rank] = std::current_exception();
            }
        };
        const auto started = Clock::now();
        if (mode == "serial")
            for (int i = 0; i < count; ++i)
                run(i);
        else
        {
            std::vector<std::thread> workers;
            for (int i = 0; i < count; ++i)
                workers.emplace_back(run, i);
            for (auto &worker : workers)
                worker.join();
        }
        for (const auto &error : errors)
            if (error)
                std::rethrow_exception(error);
        const double seconds = std::chrono::duration<double>(Clock::now() - started).count();
        const double maximum = *std::max_element(worst.begin(), worst.end());
        std::cout << std::setprecision(17) << "{\"mode\":\"" << mode << "\",\"catalog\":\""
                  << catalog << "\",\"workers\":" << count << ",\"rounds\":" << rounds
                  << ",\"completed\":" << completed << ",\"maximum_scaled_difference\":" << maximum
                  << ",\"reference_signature\":\"" << signature << "\""
                  << ",\"seconds\":" << seconds << "}\n";
        return maximum <= 1e-8 ? 0 : 2;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
